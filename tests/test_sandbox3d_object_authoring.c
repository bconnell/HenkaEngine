#include <henka/authoring_morph.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <float.h>
#include <math.h>
#include <errno.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_timer.h>

#include "test_suite.h"

#include <henka/memory.h>
#include <henka/model.h>
#include <henka/assets.h>

#include "../engine/src/ui/ui_internal.h"
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/henka_internal.h"
#include "../engine/src/scene/scene_internal.h"
#include "../examples/sandbox3d/modeling_operator.h"
#include "../examples/sandbox3d/modeling_selection_commands.h"
#include "../examples/sandbox3d/modeling_selection_scene.h"
#include "../examples/sandbox3d/object_authoring_tools.h"
#include "../examples/sandbox3d/native_authoring_registry.h"

/* Parallel and failed runs must never open or remove an earlier fixture.
 * Preserve the requested file extension; reserve ownership atomically. */
static FILE* henka_test_reserve_authoring_fixture(
    const char* stem, const char* extension, char* path, size_t capacity)
{
    const Uint64 ticks = SDL_GetTicksNS();
    for (uint32_t ordinal = 0U;; ++ordinal)
    {
        const int n = snprintf(path, capacity, "%s-%llu-%u.%s",
            stem, (unsigned long long)ticks, (unsigned)ordinal, extension);
        if (n < 0 || (size_t)n >= capacity) return NULL;
        FILE* file = NULL;
#ifdef _WIN32
        const int error = fopen_s(&file, path, "wbx");
#else
        errno = 0;
        file = fopen(path, "wbx");
        const int error = errno;
#endif
        if (file) return file;
        if (error != EEXIST || ordinal == UINT32_MAX) return NULL;
    }
}

static size_t henka_test_quad_grid_vertex_index(
    size_t column,
    size_t row,
    size_t vertex_columns)
{
    return row * vertex_columns + column;
}

static henka_result henka_test_make_quad_grid(
    henka_authoring_mesh* mesh,
    size_t face_columns,
    size_t face_rows,
    henka_authoring_vertex_id* out_vertices,
    size_t vertex_capacity)
{
    size_t vertex_columns;
    size_t vertex_rows;
    size_t vertex_count;
    size_t row;
    size_t column;
    henka_result result;

    if (mesh == NULL || out_vertices == NULL || face_columns == 0U || face_rows == 0U ||
        face_columns == SIZE_MAX || face_rows == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    vertex_columns = face_columns + 1U;
    vertex_rows = face_rows + 1U;
    if (vertex_columns > SIZE_MAX / vertex_rows)
    {
        return HENKA_ERROR_LIMIT;
    }
    vertex_count = vertex_columns * vertex_rows;
    if (vertex_count > vertex_capacity)
    {
        return HENKA_ERROR_LIMIT;
    }
    for (row = 0U; row < vertex_rows; ++row)
    {
        for (column = 0U; column < vertex_columns; ++column)
        {
            result = henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){(float)column, 0.0f, (float)row},
                (henka_vec2){(float)column, (float)row},
                0U,
                &out_vertices[henka_test_quad_grid_vertex_index(column, row, vertex_columns)]);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
        }
    }
    for (row = 0U; row < face_rows; ++row)
    {
        for (column = 0U; column < face_columns; ++column)
        {
            const henka_authoring_vertex_id face_vertices[4] = {
                out_vertices[henka_test_quad_grid_vertex_index(column, row, vertex_columns)],
                out_vertices[henka_test_quad_grid_vertex_index(column + 1U, row, vertex_columns)],
                out_vertices[henka_test_quad_grid_vertex_index(column + 1U, row + 1U, vertex_columns)],
                out_vertices[henka_test_quad_grid_vertex_index(column, row + 1U, vertex_columns)]};
            henka_authoring_face_id face_id;
            result = henka_authoring_mesh_add_face(
                mesh, face_vertices, 4U, 0U, true, &face_id);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
        }
    }
    return HENKA_SUCCESS;
}

static bool henka_test_selection_is_coherent(
    const sandbox3d_authoring_object* object)
{
    const henka_authoring_face_id selected_face =
        sandbox3d_authoring_object_get_selected_face(object);
    const uint32_t active_component_id =
        sandbox3d_authoring_object_get_active_component_id(object);
    const size_t selected_count =
        sandbox3d_authoring_object_get_selected_component_count(object);
    bool selected_face_found = selected_face == HENKA_AUTHORING_INVALID_ID;
    bool active_component_found = active_component_id == HENKA_AUTHORING_INVALID_ID;
    size_t index;

    if (object == NULL || sandbox3d_authoring_object_get_selection_mode(object) !=
            SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return false;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        uint32_t component_id = HENKA_AUTHORING_INVALID_ID;
        if (sandbox3d_authoring_object_get_selected_component_at(
                object, index, &component_id) != HENKA_SUCCESS)
        {
            return false;
        }
        if (component_id == selected_face) selected_face_found = true;
        if (component_id == active_component_id) active_component_found = true;
    }
    return selected_face_found && active_component_found;
}

static henka_result henka_test_make_closed_quad_ring(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id* out_vertices,
    size_t vertex_capacity)
{
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 1.0f}};
    const henka_authoring_vertex_id faces[4][4] = {
        {1U, 5U, 6U, 2U}, {2U, 6U, 7U, 3U},
        {3U, 7U, 8U, 4U}, {4U, 8U, 5U, 1U}};
    henka_result result;
    size_t index;

    if (mesh == NULL || out_vertices == NULL || vertex_capacity < 8U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < 8U; ++index)
    {
        const henka_vec2 uv = index < 4U
            ? (henka_vec2){0.0f, 0.0f}
            : (henka_vec2){0.0f, 1.0f};
        result = henka_authoring_mesh_add_vertex(
            mesh, positions[index], uv, 0U, &out_vertices[index]);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        result = henka_authoring_mesh_add_face(
            mesh, faces[index], 4U, 0U, true,
            &(henka_authoring_face_id){0U});
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result henka_test_find_edge_between_vertices(
    const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    henka_authoring_edge_id* out_edge)
{
    size_t incident_count;
    size_t incident_index;
    size_t match_count = 0U;
    henka_authoring_edge_id match = HENKA_AUTHORING_INVALID_ID;

    if (mesh == NULL || out_edge == NULL || first == HENKA_AUTHORING_INVALID_ID ||
        second == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    incident_count = henka_authoring_mesh_get_vertex_edge_count(mesh, first);
    *out_edge = HENKA_AUTHORING_INVALID_ID;
    for (incident_index = 0U; incident_index < incident_count; ++incident_index)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_vertex_edge_at(
                mesh, first, incident_index, &edge_id) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge != NULL &&
            ((edge->vertices[0] == first && edge->vertices[1] == second) ||
             (edge->vertices[0] == second && edge->vertices[1] == first)))
        {
            match = edge_id;
            ++match_count;
        }
    }
    if (match_count != 1U)
    {
        return HENKA_ERROR_UNKNOWN;
    }
    *out_edge = match;
    return HENKA_SUCCESS;
}

static bool henka_test_selected_edge_contains(
    const sandbox3d_authoring_object* object,
    henka_authoring_edge_id edge_id)
{
    const size_t selected_count = sandbox3d_authoring_object_get_selected_component_count(object);
    size_t selected_index;
    for (selected_index = 0U; selected_index < selected_count; ++selected_index)
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        if (sandbox3d_authoring_object_get_selected_component_at(
                object, selected_index, &selected_id) == HENKA_SUCCESS &&
            selected_id == edge_id)
        {
            return true;
        }
    }
    return false;
}

static bool henka_test_edge_set_matches(
    const henka_authoring_mesh* mesh,
    const sandbox3d_authoring_object* object,
    const henka_authoring_edge_id* expected_edges,
    size_t expected_count)
{
    henka_authoring_mesh_desc desc;
    size_t physical_slot;
    size_t expected_index;
    uint32_t previous_id = 0U;

    if (mesh == NULL || object == NULL || expected_edges == NULL ||
        sandbox3d_authoring_object_get_selected_component_count(object) != expected_count)
    {
        return false;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    for (expected_index = 0U; expected_index < expected_count; ++expected_index)
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        if (sandbox3d_authoring_object_get_selected_component_at(
                object, expected_index, &selected_id) != HENKA_SUCCESS ||
            !henka_test_selected_edge_contains(object, expected_edges[expected_index]) ||
            (expected_index > 0U && selected_id <= previous_id))
        {
            return false;
        }
        previous_id = selected_id;
    }
    for (physical_slot = 0U; physical_slot < desc.max_edges; ++physical_slot)
    {
        henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_get_edge_id_at(mesh, physical_slot, &edge_id) == HENKA_SUCCESS)
        {
            bool expected = false;
            for (expected_index = 0U; expected_index < expected_count; ++expected_index)
            {
                if (expected_edges[expected_index] == edge_id)
                {
                    expected = true;
                    break;
                }
            }
            if (henka_test_selected_edge_contains(
                    object, edge_id) != expected)
            {
                return false;
            }
        }
    }
    return true;
}

static bool henka_test_edges_share_vertex(
    const henka_authoring_mesh* mesh,
    henka_authoring_edge_id first_id,
    henka_authoring_edge_id second_id)
{
    const henka_authoring_edge* first = henka_authoring_mesh_get_edge(mesh, first_id);
    const henka_authoring_edge* second = henka_authoring_mesh_get_edge(mesh, second_id);
    return first != NULL && second != NULL &&
        ((first->vertices[0] == second->vertices[0]) ||
         (first->vertices[0] == second->vertices[1]) ||
         (first->vertices[1] == second->vertices[0]) ||
         (first->vertices[1] == second->vertices[1]));
}

static henka_result henka_test_create_authoring_object_from_source(
    henka_engine* engine,
    henka_scene* scene,
    const henka_authoring_mesh* source,
    const char* name,
    henka_entity* out_entity,
    sandbox3d_authoring_object** out_object)
{
    henka_entity entity;
    henka_result result;

    if (out_entity == NULL || out_object == NULL || engine == NULL || scene == NULL ||
        source == NULL || name == NULL || name[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_entity = HENKA_INVALID_ENTITY;
    *out_object = NULL;
    entity = henka_scene_create_entity_named(scene, name);
    if (entity == HENKA_INVALID_ENTITY)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    result = sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, out_object);
    if (result != HENKA_SUCCESS)
    {
        henka_scene_destroy_entity(scene, entity);
        return result;
    }
    *out_entity = entity;
    return HENKA_SUCCESS;
}

static void henka_test_destroy_authoring_object(
    henka_scene* scene,
    henka_entity entity,
    sandbox3d_authoring_object* object)
{
    sandbox3d_authoring_object_destroy(object);
    if (scene != NULL && entity != HENKA_INVALID_ENTITY)
    {
        henka_scene_destroy_entity(scene, entity);
    }
}

static bool henka_test_saved_files_equal(const char* first_path, const char* second_path)
{
    FILE* first = first_path != NULL ? fopen(first_path, "rb") : NULL;
    FILE* second = second_path != NULL ? fopen(second_path, "rb") : NULL;
    bool equal = first != NULL && second != NULL;

    if (equal)
    {
        for (;;)
        {
            const int first_byte = fgetc(first);
            const int second_byte = fgetc(second);
            if (first_byte != second_byte)
            {
                equal = false;
                break;
            }
            if (first_byte == EOF)
            {
                break;
            }
        }
        if (ferror(first) || ferror(second))
        {
            equal = false;
        }
    }
    if (first != NULL)
    {
        fclose(first);
    }
    if (second != NULL)
    {
        fclose(second);
    }
    return equal;
}

static henka_result henka_test_create_face_move_collapse_mesh(
    henka_authoring_mesh** out_mesh,
    henka_authoring_face_id* out_selected_face)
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
    const henka_authoring_mesh_desc desc = {8U, 10U, 3U, 4U};
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id faces[3];
    henka_result result;
    size_t index;

    if (out_mesh == NULL || out_selected_face == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_mesh = NULL;
    *out_selected_face = HENKA_AUTHORING_INVALID_ID;
    result = henka_authoring_mesh_create(&desc, out_mesh);
    for (index = 0U; result == HENKA_SUCCESS && index < 8U; ++index)
    {
        result = henka_authoring_mesh_add_vertex(
            *out_mesh,
            positions[index],
            (henka_vec2){positions[index].x, positions[index].z},
            0U,
            &vertices[index]);
    }
    for (index = 0U; result == HENKA_SUCCESS && index < 3U; ++index)
    {
        const henka_authoring_vertex_id face_vertices[4] = {
            vertices[face_vertex_indices[index][0]],
            vertices[face_vertex_indices[index][1]],
            vertices[face_vertex_indices[index][2]],
            vertices[face_vertex_indices[index][3]]};
        result = henka_authoring_mesh_add_face(
            *out_mesh, face_vertices, 4U, 0U, true, &faces[index]);
    }
    if (result == HENKA_SUCCESS && !henka_authoring_mesh_validate(*out_mesh))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        *out_selected_face = faces[1];
    }
    return result;
}

static void henka_test_sandbox3d_modeling_operator_face_move_failure_atomicity(void)
{
    const char* before_path = "build/test_tmp/face_move_failure_atomicity_before.hams";
    const char* after_reject_path = "build/test_tmp/face_move_failure_atomicity_after_reject.hams";
    const char* after_undo_path = "build/test_tmp/face_move_failure_atomicity_after_undo.hams";
    const char* committed_path = "build/test_tmp/face_move_failure_atomicity_committed.hams";
    const char* after_redo_path = "build/test_tmp/face_move_failure_atomicity_after_redo.hams";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_authoring_mesh* source = NULL;
    henka_authoring_face_id selected_face = HENKA_AUTHORING_INVALID_ID;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_mesh* source_before;
    henka_mesh* render_before = NULL;
    henka_mesh* render_after = NULL;
    henka_bounds bounds_before = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    henka_bounds bounds_after = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    uint64_t revision_before;
    uint64_t revision_after;
    uint32_t selected_component = HENKA_AUTHORING_INVALID_ID;
    const size_t allocations_before = henka_memory_get_allocation_count();

    config.application_name = "Henka Face Move Failure Atomicity Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_face_move_collapse_mesh(
        &source, &selected_face) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Deterministic Face Move Source", &entity, &object) ==
        HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_face, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selection_mode(object) ==
        SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_component) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selected_component == selected_face);
    source_before = sandbox3d_authoring_object_get_mesh(object);
    revision_before = sandbox3d_authoring_object_get_geometry_revision(object);
    HENKA_TEST_ASSERT(source_before != NULL && revision_before != 0U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &render_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_before != NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene, entity, &bounds_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(object, before_path) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MOVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_X) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.1f, false, false) == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(session.active);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.state == SANDBOX3D_MODELING_OPERATOR_STATE_IDLE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) == source_before);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object) == revision_before);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &render_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_after == render_before);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene, entity, &bounds_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(bounds_after.center.x == bounds_before.center.x &&
        bounds_after.center.y == bounds_before.center.y &&
        bounds_after.center.z == bounds_before.center.z &&
        bounds_after.extents.x == bounds_before.extents.x &&
        bounds_after.extents.y == bounds_before.extents.y &&
        bounds_after.extents.z == bounds_before.extents.z);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selection_mode(object) ==
        SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_component) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selected_component == selected_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(
        object, after_reject_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_saved_files_equal(before_path, after_reject_path));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(
        object, after_undo_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_saved_files_equal(before_path, after_undo_path));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MOVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.1f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object) == revision_before);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(
        object, after_reject_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_saved_files_equal(before_path, after_reject_path));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    revision_after = sandbox3d_authoring_object_get_geometry_revision(object);
    HENKA_TEST_ASSERT(revision_after > revision_before);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(
        object, committed_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_test_saved_files_equal(before_path, committed_path));

    /* Cross every allocation boundary before the first successful undo.
     * Neither a partial stack move nor a replacement render may escape. */
    source_before = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &render_before) == HENKA_SUCCESS);
    for (size_t budget = 0U; ; ++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result attempt = sandbox3d_authoring_object_undo(object);
        henka_memory_test_disable_failures();
        if (attempt == HENKA_SUCCESS) break;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) == source_before);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source_before));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object) == revision_after);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_face);
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &render_after) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(render_after == render_before);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) != HENKA_SUCCESS);
        /* Distinguish the injected failure from a persistent failure. */
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
        source_before = sandbox3d_authoring_object_get_mesh(object);
        revision_after = sandbox3d_authoring_object_get_geometry_revision(object);
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &render_before) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(
        object, after_undo_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_saved_files_equal(before_path, after_undo_path));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(
        object, after_redo_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_saved_files_equal(committed_path, after_redo_path));

    henka_test_destroy_authoring_object(scene, entity, object);
    object = NULL;
    henka_authoring_mesh_destroy(source);
    source = NULL;
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    (void)remove(before_path);
    (void)remove(after_reject_path);
    (void)remove(after_undo_path);
    (void)remove(committed_path);
    (void)remove(after_redo_path);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);
}

static void henka_test_sandbox3d_object_authoring_triangulate_face(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    const henka_vec3 positions[5] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
        {1.0f, 0.75f, 0.0f}, {0.0f, 2.0f, 0.0f}};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id vertices[5];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;
    config.application_name = "Henka Triangulate Face Authoring Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 5U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            9U, &vertices[index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, vertices, 5U, 9U, true, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Triangulate Face", &entity, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, face_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.vertices == 5U && before.edges == 5U && before.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_triangulate_selected_face(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == 5U && after.edges == 7U && after.faces == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_id) != NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_id)->corner_count == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_triangulates_closed_face(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
    henka_entity entity = HENKA_INVALID_ENTITY;
    bool passed = false;

    config.application_name = "Henka Closed-Manifold Face Triangulation Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &source) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(source, 0U, &face_id) != HENKA_SUCCESS ||
        henka_test_create_authoring_object_from_source(
            engine, scene, source, "Closed-Manifold Triangulation", &entity, &object) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    if (sandbox3d_authoring_object_select_component(object, face_id, false) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    if (before.vertices != 8U || before.edges != 12U || before.faces != 6U ||
        sandbox3d_authoring_object_triangulate_selected_face(object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    if (after.vertices != before.vertices || after.edges != before.edges + 1U ||
        after.faces != before.faces + 1U ||
        henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), face_id) == NULL ||
        henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), face_id)->corner_count != 3U ||
        !henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)) ||
        sandbox3d_authoring_object_get_selected_component_count(object) != 1U ||
        sandbox3d_authoring_object_get_selected_component_at(object, 0U, &selected_id) !=
            HENKA_SUCCESS || selected_id != face_id)
    {
        goto cleanup;
    }
    if (sandbox3d_authoring_object_undo(object) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces !=
            before.faces ||
        sandbox3d_authoring_object_redo(object) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces !=
            after.faces ||
        !henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)))
    {
        goto cleanup;
    }
    passed = true;

cleanup:
    if (!passed)
    {
        (void)fprintf(stderr,
            "closed-manifold Sandbox face triangulation, selection, or history failed\n");
        ++g_henka_test_failures;
    }
    if (source != NULL) henka_authoring_mesh_destroy(source);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_poke_face(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Poke Face Authoring Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Poke Face", &entity, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_poke_selected_face(object) ==
        HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U);
    HENKA_TEST_ASSERT(after.edges == before.edges + 4U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_triangulate_face(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    const henka_vec3 positions[5] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
        {1.0f, 0.75f, 0.0f}, {0.0f, 2.0f, 0.0f}};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[5];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;
    config.application_name = "Henka Triangulate Face Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 5U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            9U, &vertices[index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, vertices, 5U, 9U, true, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Triangulate Face Operator", &entity, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, face_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_TRIANGULATE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.state == SANDBOX3D_MODELING_OPERATOR_STATE_PREVIEW);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_TRIANGULATE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices && after.edges == before.edges + 2U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 2U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_id) != NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_id)->corner_count == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_triangulate_faces(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[12] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
        {1.0f, 0.75f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {5.0f, 0.0f, 0.0f}, {7.0f, 0.0f, 0.0f}, {7.0f, 2.0f, 0.0f},
        {6.0f, 0.75f, 0.0f}, {5.0f, 2.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 1.0f}};
    const size_t first_face_vertex_count = 5U;
    const size_t second_face_vertex_count = 5U;
    const size_t third_face_vertex_count = 3U;
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[12];
    henka_authoring_vertex_id first_face_vertices[5];
    henka_authoring_vertex_id second_face_vertices[5];
    henka_authoring_vertex_id third_face_vertices[3];
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id shared_vertex_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_mesh* source_mesh_before_preview = NULL;
    const henka_authoring_face* source_first_face_before_preview = NULL;
    const henka_authoring_face* source_shared_face_before_preview = NULL;
    henka_authoring_vertex_id source_first_vertices_before[5];
    henka_authoring_edge_id source_first_edges_before[5];
    henka_vec2 source_first_uvs_before[5];
    henka_authoring_vertex_id source_shared_vertices_before[3];
    henka_authoring_edge_id source_shared_edges_before[3];
    henka_vec2 source_shared_uvs_before[3];
    henka_vec3 source_vertex_positions_before[12];
    henka_vec2 source_vertex_uvs_before[12];
    uint32_t source_vertex_materials_before[12];
    bool source_vertex_active_before[12];
    uint32_t source_first_material_before = 0U;
    uint32_t source_shared_material_before = 0U;
    bool source_first_smooth_before = false;
    bool source_shared_smooth_before = false;
    henka_mesh* source_scene_mesh_before_preview = NULL;
    henka_mesh* preview_scene_mesh = NULL;
    henka_mesh* scene_mesh_after_cancel = NULL;
    uint64_t geometry_revision_before_preview = 0U;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_result preview_result;
    size_t index;

    config.application_name = "Henka Batch Triangulate Faces Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 12U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            11U, &vertices[index]) == HENKA_SUCCESS);
    }
    for (index = 0U; index < first_face_vertex_count; ++index)
    {
        first_face_vertices[index] = vertices[index];
        second_face_vertices[index] = vertices[index + 5U];
    }
    third_face_vertices[0] = vertices[0];
    third_face_vertices[1] = vertices[10];
    third_face_vertices[2] = vertices[11];
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, first_face_vertices, first_face_vertex_count, 11U, true, &face_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, second_face_vertices, second_face_vertex_count, 11U, true, &face_ids[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, third_face_vertices, third_face_vertex_count, 11U, true,
        &shared_vertex_face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Batch Triangulate Faces Operator", &entity, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_TRIANGULATE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_TRIANGULATE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices);
    HENKA_TEST_ASSERT(after.edges == before.edges + 4U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 4U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_ids[0])->corner_count == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_ids[1])->corner_count == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_clear_component_selection(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, shared_vertex_face_id, true) == HENKA_SUCCESS);
    source_mesh_before_preview = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(source_mesh_before_preview != NULL);
    source_first_face_before_preview = henka_authoring_mesh_get_face(
        source_mesh_before_preview, face_ids[0]);
    source_shared_face_before_preview = henka_authoring_mesh_get_face(
        source_mesh_before_preview, shared_vertex_face_id);
    HENKA_TEST_ASSERT(source_first_face_before_preview != NULL);
    HENKA_TEST_ASSERT(source_shared_face_before_preview != NULL);
    HENKA_TEST_ASSERT(source_first_face_before_preview->corner_count == 5U);
    HENKA_TEST_ASSERT(source_shared_face_before_preview->corner_count == 3U);
    memcpy(source_first_vertices_before,
        source_first_face_before_preview->vertices,
        sizeof(source_first_vertices_before));
    memcpy(source_first_edges_before,
        source_first_face_before_preview->edges,
        sizeof(source_first_edges_before));
    memcpy(source_first_uvs_before,
        source_first_face_before_preview->uvs,
        sizeof(source_first_uvs_before));
    memcpy(source_shared_vertices_before,
        source_shared_face_before_preview->vertices,
        sizeof(source_shared_vertices_before));
    memcpy(source_shared_edges_before,
        source_shared_face_before_preview->edges,
        sizeof(source_shared_edges_before));
    memcpy(source_shared_uvs_before,
        source_shared_face_before_preview->uvs,
        sizeof(source_shared_uvs_before));
    source_first_material_before = source_first_face_before_preview->material_region;
    source_shared_material_before = source_shared_face_before_preview->material_region;
    source_first_smooth_before = source_first_face_before_preview->smooth;
    source_shared_smooth_before = source_shared_face_before_preview->smooth;
    for (index = 0U; index < 12U; ++index)
    {
        const henka_authoring_vertex* source_vertex =
            henka_authoring_mesh_get_vertex(source_mesh_before_preview, vertices[index]);
        HENKA_TEST_ASSERT(source_vertex != NULL);
        source_vertex_positions_before[index] = source_vertex->position;
        source_vertex_uvs_before[index] = source_vertex->uv;
        source_vertex_materials_before[index] = source_vertex->material_region;
        source_vertex_active_before[index] = source_vertex->active;
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_TRIANGULATE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &source_scene_mesh_before_preview) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(source_scene_mesh_before_preview != NULL);
    geometry_revision_before_preview =
        sandbox3d_authoring_object_get_geometry_revision(object);
    preview_result = sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false);
    if (preview_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "vertex-touching face batch preview failed: result=%d\n",
            (int)preview_result);
    }
    HENKA_TEST_ASSERT(preview_result == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.state == SANDBOX3D_MODELING_OPERATOR_STATE_PREVIEW);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &preview_scene_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(preview_scene_mesh != NULL);
    HENKA_TEST_ASSERT(preview_scene_mesh != source_scene_mesh_before_preview);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) ==
        source_mesh_before_preview);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object) ==
        geometry_revision_before_preview);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices);
    HENKA_TEST_ASSERT(after.edges == before.edges);
    HENKA_TEST_ASSERT(after.faces == before.faces);
    source_first_face_before_preview = henka_authoring_mesh_get_face(
        source_mesh_before_preview, face_ids[0]);
    source_shared_face_before_preview = henka_authoring_mesh_get_face(
        source_mesh_before_preview, shared_vertex_face_id);
    HENKA_TEST_ASSERT(source_first_face_before_preview != NULL);
    HENKA_TEST_ASSERT(source_shared_face_before_preview != NULL);
    HENKA_TEST_ASSERT(source_first_face_before_preview->corner_count == 5U);
    HENKA_TEST_ASSERT(source_shared_face_before_preview->corner_count == 3U);
    HENKA_TEST_ASSERT(source_first_face_before_preview->material_region ==
        source_first_material_before);
    HENKA_TEST_ASSERT(source_shared_face_before_preview->material_region ==
        source_shared_material_before);
    HENKA_TEST_ASSERT(source_first_face_before_preview->smooth == source_first_smooth_before);
    HENKA_TEST_ASSERT(source_shared_face_before_preview->smooth == source_shared_smooth_before);
    HENKA_TEST_ASSERT(memcmp(source_first_face_before_preview->vertices,
        source_first_vertices_before, sizeof(source_first_vertices_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_first_face_before_preview->edges,
        source_first_edges_before, sizeof(source_first_edges_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_first_face_before_preview->uvs,
        source_first_uvs_before, sizeof(source_first_uvs_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_shared_face_before_preview->vertices,
        source_shared_vertices_before, sizeof(source_shared_vertices_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_shared_face_before_preview->edges,
        source_shared_edges_before, sizeof(source_shared_edges_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_shared_face_before_preview->uvs,
        source_shared_uvs_before, sizeof(source_shared_uvs_before)) == 0);
    for (index = 0U; index < 12U; ++index)
    {
        const henka_authoring_vertex* source_vertex =
            henka_authoring_mesh_get_vertex(source_mesh_before_preview, vertices[index]);
        HENKA_TEST_ASSERT(source_vertex != NULL);
        HENKA_TEST_ASSERT(source_vertex->position.x == source_vertex_positions_before[index].x);
        HENKA_TEST_ASSERT(source_vertex->position.y == source_vertex_positions_before[index].y);
        HENKA_TEST_ASSERT(source_vertex->position.z == source_vertex_positions_before[index].z);
        HENKA_TEST_ASSERT(source_vertex->uv.x == source_vertex_uvs_before[index].x);
        HENKA_TEST_ASSERT(source_vertex->uv.y == source_vertex_uvs_before[index].y);
        HENKA_TEST_ASSERT(source_vertex->material_region == source_vertex_materials_before[index]);
        HENKA_TEST_ASSERT(source_vertex->active == source_vertex_active_before[index]);
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &scene_mesh_after_cancel) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_mesh_after_cancel == source_scene_mesh_before_preview);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) ==
        source_mesh_before_preview);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object) ==
        geometry_revision_before_preview);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices);
    HENKA_TEST_ASSERT(after.edges == before.edges);
    HENKA_TEST_ASSERT(after.faces == before.faces);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source_mesh_before_preview));
    source_first_face_before_preview = henka_authoring_mesh_get_face(
        source_mesh_before_preview, face_ids[0]);
    source_shared_face_before_preview = henka_authoring_mesh_get_face(
        source_mesh_before_preview, shared_vertex_face_id);
    HENKA_TEST_ASSERT(source_first_face_before_preview != NULL);
    HENKA_TEST_ASSERT(source_shared_face_before_preview != NULL);
    HENKA_TEST_ASSERT(source_first_face_before_preview->corner_count == 5U);
    HENKA_TEST_ASSERT(source_shared_face_before_preview->corner_count == 3U);
    HENKA_TEST_ASSERT(source_first_face_before_preview->material_region ==
        source_first_material_before);
    HENKA_TEST_ASSERT(source_shared_face_before_preview->material_region ==
        source_shared_material_before);
    HENKA_TEST_ASSERT(source_first_face_before_preview->smooth == source_first_smooth_before);
    HENKA_TEST_ASSERT(source_shared_face_before_preview->smooth == source_shared_smooth_before);
    HENKA_TEST_ASSERT(memcmp(source_first_face_before_preview->vertices,
        source_first_vertices_before, sizeof(source_first_vertices_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_first_face_before_preview->edges,
        source_first_edges_before, sizeof(source_first_edges_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_first_face_before_preview->uvs,
        source_first_uvs_before, sizeof(source_first_uvs_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_shared_face_before_preview->vertices,
        source_shared_vertices_before, sizeof(source_shared_vertices_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_shared_face_before_preview->edges,
        source_shared_edges_before, sizeof(source_shared_edges_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(source_shared_face_before_preview->uvs,
        source_shared_uvs_before, sizeof(source_shared_uvs_before)) == 0);
    for (index = 0U; index < 12U; ++index)
    {
        const henka_authoring_vertex* source_vertex =
            henka_authoring_mesh_get_vertex(source_mesh_before_preview, vertices[index]);
        HENKA_TEST_ASSERT(source_vertex != NULL);
        HENKA_TEST_ASSERT(source_vertex->position.x == source_vertex_positions_before[index].x);
        HENKA_TEST_ASSERT(source_vertex->position.y == source_vertex_positions_before[index].y);
        HENKA_TEST_ASSERT(source_vertex->position.z == source_vertex_positions_before[index].z);
        HENKA_TEST_ASSERT(source_vertex->uv.x == source_vertex_uvs_before[index].x);
        HENKA_TEST_ASSERT(source_vertex->uv.y == source_vertex_uvs_before[index].y);
        HENKA_TEST_ASSERT(source_vertex->material_region == source_vertex_materials_before[index]);
        HENKA_TEST_ASSERT(source_vertex->active == source_vertex_active_before[index]);
    }

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_poke_faces(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f},
        {6.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;
    config.application_name = "Henka Poke Faces Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Poke Face Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            11U, &vertices[index]) == HENKA_SUCCESS);
    }
    {
        const henka_authoring_vertex_id first_face[4] = {
            vertices[0], vertices[1], vertices[2], vertices[3]};
        const henka_authoring_vertex_id second_face[4] = {
            vertices[4], vertices[5], vertices[6], vertices[7]};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, first_face, 4U, 11U, true, &face_ids[0]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, second_face, 4U, 11U, true, &face_ids[1]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,
        object,
        SANDBOX3D_MODELING_OPERATOR_POKE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,
        object,
        SANDBOX3D_MODELING_OPERATOR_POKE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) ==
        HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U);
    HENKA_TEST_ASSERT(after.edges == before.edges + 8U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 6U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selection_mode(object) ==
        SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(
        object) == 2U);
    {
        uint32_t selected_ids[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        for (index = 0U;
             index < sandbox3d_authoring_object_get_selected_component_count(object);
             ++index)
        {
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
                object, index, &selected_ids[index]) == HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(selected_ids[0] == before.vertices + 1U &&
            selected_ids[1] == before.vertices + 2U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_poke_connected_faces(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    const henka_vec3 positions[6] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[6];
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;

    config.application_name = "Henka Connected Poke Faces Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Connected Poke Faces Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 6U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            11U, &vertices[index]) == HENKA_SUCCESS);
    }
    {
        const henka_authoring_vertex_id first_face[4] = {
            vertices[0], vertices[1], vertices[2], vertices[3]};
        const henka_authoring_vertex_id adjacent_face[4] = {
            vertices[1], vertices[4], vertices[5], vertices[2]};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, first_face, 4U, 11U, true, &face_ids[0]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, adjacent_face, 4U, 11U, true, &face_ids[1]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_POKE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_POKE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U);
    HENKA_TEST_ASSERT(after.edges == before.edges + 8U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 6U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_inset_face(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Inset Face Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Inset Face Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine,
        scene,
        entity,
        source,
        8U,
        &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,
        object,
        SANDBOX3D_MODELING_OPERATOR_INSET) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.65f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,
        object,
        SANDBOX3D_MODELING_OPERATOR_INSET) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.65f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) ==
        HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 4U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(
        object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_face_normal(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_vec3 before_position;
    henka_vec3 after_position;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Face Normal Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Face Normal Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    before_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U)->position;

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,
        object,
        SANDBOX3D_MODELING_OPERATOR_FACE_NORMAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
        before_position.x,
        0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) ==
        HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,
        object,
        SANDBOX3D_MODELING_OPERATOR_FACE_NORMAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) ==
        HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    after_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U)->position;
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(henka_vec3_length(henka_vec3_subtract(
        after_position, before_position)) > 0.1f);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
        before_position.x,
        0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
        after_position.x,
        0.0001f);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_face_normal_large_face(void)
{
    enum { CORNER_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {64U, 128U, 16U, CORNER_COUNT};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 before_position;
    henka_vec3 after_position;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;

    config.application_name = "Henka Large Face Normal Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Large Face Normal Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, position, (henka_vec2){position.x, position.y},
            21U, &vertices[index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, vertices, CORNER_COUNT, 21U, true, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);
    before_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), vertices[0U])->position;

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FACE_NORMAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), vertices[0U])->position;
    HENKA_TEST_ASSERT(henka_vec3_length(henka_vec3_subtract(
        after_position, before_position)) > 0.1f);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), vertices[0U])->position.z,
        before_position.z,
        0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), vertices[0U])->position.z,
        after_position.z,
        0.0001f);

    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_inset_faces(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    const henka_vec3 positions[10] = {
        {-1.0f, -1.0f, 0.0f}, {1.0f, -1.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {-1.0f, 1.0f, 0.0f},
        {3.0f, -1.0f, 0.0f}, {5.0f, -1.0f, 0.0f},
        {5.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f},
        {0.0f, -2.0f, 0.0f}, {0.0f, -3.0f, 0.0f}};
    const size_t first_face_vertex_count = 4U;
    const size_t second_face_vertex_count = 4U;
    const size_t shared_face_vertex_count = 3U;
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[10];
    henka_authoring_vertex_id first_face_vertices[4];
    henka_authoring_vertex_id second_face_vertices[4];
    henka_authoring_vertex_id shared_face_vertices[3];
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id shared_vertex_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;

    config.application_name = "Henka Batch Inset Faces Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 10U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            13U, &vertices[index]) == HENKA_SUCCESS);
    }
    for (index = 0U; index < first_face_vertex_count; ++index)
    {
        first_face_vertices[index] = vertices[index];
    }
    second_face_vertices[0] = vertices[1];
    second_face_vertices[1] = vertices[4];
    second_face_vertices[2] = vertices[7];
    second_face_vertices[3] = vertices[2];
    shared_face_vertices[0] = vertices[0];
    shared_face_vertices[1] = vertices[8];
    shared_face_vertices[2] = vertices[9];
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, first_face_vertices, first_face_vertex_count, 13U, true,
        &face_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, second_face_vertices, second_face_vertex_count, 13U, true,
        &face_ids[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, shared_face_vertices, shared_face_vertex_count, 13U, true,
        &shared_vertex_face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Batch Inset Faces Operator", &entity, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_INSET) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.65f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_INSET) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.65f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 8U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 8U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_clear_component_selection(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, shared_vertex_face_id, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_INSET) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.65f, false, false) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_face_normal_batch(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id adjacent_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id vertex_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_vec3 before_positions[2];
    henka_vec3 after_positions[2];
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Batch Face Normal Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Batch Face Normal Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 1U, &face_ids[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 2U, &adjacent_face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    for (size_t index = 0U; index < 2U; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), face_ids[index]);
        HENKA_TEST_ASSERT(face != NULL && face->corner_count == 4U);
        vertex_ids[index] = face->vertices[0U];
        before_positions[index] = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), vertex_ids[index])->position;
    }
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[1], true) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FACE_NORMAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    for (size_t index = 0U; index < 2U; ++index)
    {
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), vertex_ids[index])->position.x,
            before_positions[index].x,
            0.0001f);
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FACE_NORMAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    for (size_t index = 0U; index < 2U; ++index)
    {
        after_positions[index] = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), vertex_ids[index])->position;
        HENKA_TEST_ASSERT(henka_vec3_length(henka_vec3_subtract(
            after_positions[index], before_positions[index])) > 0.1f);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    for (size_t index = 0U; index < 2U; ++index)
    {
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), vertex_ids[index])->position.x,
            before_positions[index].x,
            0.0001f);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_clear_component_selection(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, adjacent_face_id, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FACE_NORMAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_ERROR_INVALID_ARGUMENT);
    for (size_t index = 0U; index < 2U; ++index)
    {
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), vertex_ids[index])->position.x,
            before_positions[index].x,
            0.0001f);
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_subdivide_face(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Subdivide Face Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Subdivide Face Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,
        object,
        SANDBOX3D_MODELING_OPERATOR_SUBDIVIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,
        object,
        SANDBOX3D_MODELING_OPERATOR_SUBDIVIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) ==
        HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 5U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(
        object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_subdivide_faces(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Batch Subdivide Faces Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 1U, &face_ids[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Batch Subdivide Faces Operator", &entity, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SUBDIVIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SUBDIVIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 10U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 6U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selection_mode(object) ==
        SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_subdivide_vertex_only_contact(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    const henka_vec3 positions[7] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
        {0.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}, {4.0f, 4.0f, 0.0f},
        {2.0f, 4.0f, 0.0f}};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[7];
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;

    config.application_name = "Henka Vertex-Only Subdivide Rejection Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 7U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            11U, &vertices[index]) == HENKA_SUCCESS);
    }
    {
        const henka_authoring_vertex_id first_face[4] = {
            vertices[0], vertices[1], vertices[2], vertices[3]};
        const henka_authoring_vertex_id second_face[4] = {
            vertices[2], vertices[4], vertices[5], vertices[6]};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, first_face, 4U, 11U, true, &face_ids[0]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, second_face, 4U, 11U, true, &face_ids[1]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Vertex-Only Subdivide Rejection", &entity, &object) ==
        HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SUBDIVIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_ERROR_INVALID_ARGUMENT);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices);
    HENKA_TEST_ASSERT(after.edges == before.edges);
    HENKA_TEST_ASSERT(after.faces == before.faces);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selection_mode(object) ==
        SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_subdivide_connected_faces(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    const henka_vec3 positions[6] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[6];
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;

    config.application_name = "Henka Connected Subdivide Faces Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 6U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            11U, &vertices[index]) == HENKA_SUCCESS);
    }
    {
        const henka_authoring_vertex_id first_face[4] = {
            vertices[0], vertices[1], vertices[2], vertices[3]};
        const henka_authoring_vertex_id adjacent_face[4] = {
            vertices[1], vertices[4], vertices[5], vertices[2]};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, first_face, 4U, 11U, true, &face_ids[0]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, adjacent_face, 4U, 11U, true, &face_ids[1]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Connected Subdivide Faces Operator", &entity, &object) ==
        HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SUBDIVIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SUBDIVIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 9U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 6U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selection_mode(object) ==
        SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_bevel_faces(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id vertex_only_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Batch Bevel Faces Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 2U, &face_ids[1]) == HENKA_SUCCESS);
    {
        henka_authoring_vertex_id extra_vertices[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_vertex_id vertex_only_face_vertices[3] = {
            5U, HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, (henka_vec3){-1.0f, -1.0f, 2.0f}, (henka_vec2){0.0f, 0.0f},
            0U, &extra_vertices[0]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, (henka_vec3){-2.0f, -1.0f, 1.0f}, (henka_vec2){1.0f, 0.0f},
            0U, &extra_vertices[1]) == HENKA_SUCCESS);
        vertex_only_face_vertices[1] = extra_vertices[0];
        vertex_only_face_vertices[2] = extra_vertices[1];
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, vertex_only_face_vertices, 3U, 0U, false,
            &vertex_only_face_id) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Batch Bevel Faces Operator", &entity, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 8U);
    HENKA_TEST_ASSERT(after.faces == before.faces + 8U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selection_mode(object) ==
        SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, vertex_only_face_id, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_bevel_vertices(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t selected_count;
    size_t index;

    config.application_name = "Henka Bevel Vertices Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Bevel Vertices Operator", &entity, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices > before.vertices);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U) == NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selection_mode(object) ==
        SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    selected_count = sandbox3d_authoring_object_get_selected_component_count(object);
    HENKA_TEST_ASSERT(selected_count > 0U);
    for (index = 0U; index < selected_count; ++index)
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, index, &selected_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected_id != 1U);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), selected_id) != NULL);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U) != NULL);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    selected_count = sandbox3d_authoring_object_get_selected_component_count(object);
    HENKA_TEST_ASSERT(selected_count > 0U);
    for (index = 0U; index < selected_count; ++index)
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, index, &selected_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected_id != 1U);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), selected_id) != NULL);
    }

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_flip_face(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id second_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id before_vertices[4];
    henka_authoring_edge_id before_edges[4];
    henka_vec2 before_uvs[4];
    const henka_authoring_face* before_face;
    const henka_authoring_face* after_face;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t corner;

    config.application_name = "Henka Flip Face Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Flip Face Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 3U, &second_face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);
    before_face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_id);
    HENKA_TEST_ASSERT(before_face != NULL && before_face->corner_count == 4U);
    for (corner = 0U; corner < 4U; ++corner)
    {
        before_vertices[corner] = before_face->vertices[corner];
        before_edges[corner] = before_face->edges[corner];
        before_uvs[corner] = before_face->uvs[corner];
    }

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FLIP_FACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == face_id);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FLIP_FACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after_face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_id);
    HENKA_TEST_ASSERT(after_face != NULL && henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    for (corner = 0U; corner < 4U; ++corner)
    {
        const size_t source_corner = corner == 0U ? 0U : 4U - corner;
        const size_t source_edge = 3U - corner;
        HENKA_TEST_ASSERT(
            after_face->vertices[corner] == before_vertices[source_corner] &&
            after_face->edges[corner] == before_edges[source_edge] &&
            after_face->uvs[corner].x == before_uvs[source_corner].x &&
            after_face->uvs[corner].y == before_uvs[source_corner].y);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after_face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_id);
    HENKA_TEST_ASSERT(after_face != NULL);
    for (corner = 0U; corner < 4U; ++corner)
    {
        HENKA_TEST_ASSERT(
            after_face->vertices[corner] == before_vertices[corner] &&
            after_face->edges[corner] == before_edges[corner] &&
            after_face->uvs[corner].x == before_uvs[corner].x &&
            after_face->uvs[corner].y == before_uvs[corner].y);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_clear_component_selection(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, second_face_id, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FLIP_FACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_delete_faces(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t face_id;

    config.application_name = "Henka Delete Faces Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Delete Faces Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.faces == 6U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_FACES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_FACES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.faces == before.faces - 1U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(
        object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_clear_component_selection(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 2U, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_FACES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces - 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    sandbox3d_authoring_object_clear_component_selection(object);
    for (face_id = 1U; face_id <= before.faces; ++face_id)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, (uint32_t)face_id, face_id != 1U) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_FACES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_delete_edge(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[9];
    henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Delete Edge Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Delete Edge Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 2U, vertices, 9U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[1U], vertices[4U], &edge_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.vertices == 9U && before.edges == 12U && before.faces == 4U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == 9U && after.edges == 7U && after.faces == 2U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), edge_id) == NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_dissolve_edge(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[9];
    henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Dissolve Edge Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Dissolve Edge Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 2U, vertices, 9U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[1U], vertices[4U], &edge_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.vertices == 9U && before.edges == 12U && before.faces == 4U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DISSOLVE_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DISSOLVE_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges - 1U &&
        after.faces == before.faces - 1U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_dissolve_vertices(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id loose_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Dissolve Vertices Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Dissolve Vertices Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 1.0f, 1.0f, 1.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source,
        (henka_vec3){2.0f, 0.0f, 0.0f},
        (henka_vec2){0.0f, 0.0f},
        0U,
        &loose_vertex) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, loose_vertex, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.vertices == 9U && before.faces == 6U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DISSOLVE_VERTICES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DISSOLVE_VERTICES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U &&
        after.faces == before.faces &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_delete_vertices(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id loose_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Delete Vertices Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Delete Vertices Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 1.0f, 1.0f, 1.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source,
        (henka_vec3){2.0f, 0.0f, 0.0f},
        (henka_vec2){0.0f, 0.0f},
        0U,
        &loose_vertex) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, loose_vertex, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.vertices == 9U && before.faces == 6U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_VERTICES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_VERTICES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U &&
        after.faces == before.faces &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_merge_vertices_center(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Merge Center Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Merge Center Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 2U, true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.vertices == 4U && before.faces == 1U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MERGE_VERTICES_CENTER) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MERGE_VERTICES_CENTER) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U &&
        after.faces == before.faces &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_merge_vertices_active(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Merge Active Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Merge Active Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 2U, true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.vertices == 4U && before.faces == 1U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MERGE_VERTICES_ACTIVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MERGE_VERTICES_ACTIVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U &&
        after.faces == before.faces &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_merge_vertices_distance(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Merge Distance Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Merge Distance Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_merge_distance(object, 2.0f) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 2U, true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.vertices == 4U && before.faces == 1U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MERGE_VERTICES_DISTANCE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MERGE_VERTICES_DISTANCE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U &&
        after.faces == before.faces &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_boundary_loop_fill(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_face* removed_face;
    henka_authoring_edge_id hole_edges[4];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t corner;

    config.application_name = "Henka Boundary Fill Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Fill Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    removed_face = henka_authoring_mesh_get_face(source, 1U);
    HENKA_TEST_ASSERT(removed_face != NULL && removed_face->corner_count == 4U);
    for (corner = 0U; corner < 4U; ++corner)
    {
        hole_edges[corner] = removed_face->edges[corner];
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_remove_face(
        source, removed_face->id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, hole_edges[0], false) == HENKA_SUCCESS);
    for (corner = 1U; corner < 4U; ++corner)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, hole_edges[corner], true) == HENKA_SUCCESS);
    }
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.faces == 5U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FILL_BOUNDARY_LOOP) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FILL_BOUNDARY_LOOP) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces + 1U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);

    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_boundary_loop_batch_fill(void)
{
    const henka_authoring_mesh_desc desc = {24U, 48U, 12U, 12U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_face* first_face;
    const henka_authoring_face* second_face;
    henka_authoring_edge_id hole_edges[8];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;

    config.application_name = "Henka Boundary Loop Batch Fill Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Loop Batch Fill Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    first_face = henka_authoring_mesh_get_face(source, 1U);
    second_face = henka_authoring_mesh_get_face(source, 2U);
    HENKA_TEST_ASSERT(first_face != NULL && second_face != NULL);
    HENKA_TEST_ASSERT(first_face->corner_count == 4U && second_face->corner_count == 4U);
    for (index = 0U; index < 4U; ++index)
    {
        hole_edges[index] = first_face->edges[index];
        hole_edges[index + 4U] = second_face->edges[index];
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_remove_face(source, first_face->id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_remove_face(source, second_face->id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 12U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, hole_edges[0], false) == HENKA_SUCCESS);
    for (index = 1U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, hole_edges[index], true) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 8U);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(before.vertices == 8U && before.edges == 12U && before.faces == 4U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FILL_BOUNDARY_LOOP) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_FILL_BOUNDARY_LOOP) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces + 2U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selection_mode(object) ==
        SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_scene_policy(void)
{
    henka_scene* scene;
    henka_entity first;
    henka_entity second;
    henka_entity helper;
    henka_entity stale;
    henka_entity entities[4];
    size_t count;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    first = henka_scene_create_entity_named(scene, "First");
    second = henka_scene_create_entity_named(scene, "Second");
    helper = henka_scene_create_entity_named(scene, "Editor Helper");
    HENKA_TEST_ASSERT(first != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(second != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(helper != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_flags(scene, helper, HENKA_SCENE_ENTITY_FLAG_HELPER) == HENKA_SUCCESS);

    count = sandbox3d_object_authoring_collect_user_entities(scene, entities, 1U);
    HENKA_TEST_ASSERT(count == 2U);
    HENKA_TEST_ASSERT(entities[0] == first);
    count = sandbox3d_object_authoring_collect_user_entities(scene, entities, 4U);
    HENKA_TEST_ASSERT(count == 2U);
    HENKA_TEST_ASSERT(entities[0] == first);
    HENKA_TEST_ASSERT(entities[1] == second);
    HENKA_TEST_ASSERT(sandbox3d_object_authoring_collect_user_entities(scene, NULL, 0U) == 2U);
    HENKA_TEST_ASSERT(!sandbox3d_object_authoring_can_edit_entity(scene, helper));

    henka_scene_destroy_entity(scene, second);
    stale = second;
    HENKA_TEST_ASSERT(!henka_scene_is_entity_valid(scene, stale));
    HENKA_TEST_ASSERT(!sandbox3d_object_authoring_can_edit_entity(scene, stale));
    HENKA_TEST_ASSERT(sandbox3d_object_authoring_collect_user_entities(scene, entities, 4U) == 1U);
    HENKA_TEST_ASSERT(entities[0] == first);

    henka_scene_destroy(scene);
}

static void henka_test_sandbox3d_modeling_operator_session(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_entity entity;
    henka_mesh* previous_mesh = NULL;
    henka_mesh* original_render_mesh = NULL;
    henka_mesh* preview_render_mesh = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_mesh* mesh;
    const henka_authoring_vertex* vertex;
    henka_authoring_mesh_counts bevel_counts;
    henka_vec3 original_position;
    uint64_t geometry_revision_before_preview;
    uint64_t geometry_revision_after_commit;
    const size_t allocations_before = henka_memory_get_allocation_count();

    config.application_name = "Henka Modeling Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Modeling Operator Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, entity, previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object) == 1U);
    geometry_revision_before_preview =
        sandbox3d_authoring_object_get_geometry_revision(object);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &original_render_mesh) == HENKA_SUCCESS);

    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    mesh = sandbox3d_authoring_object_get_mesh(object);
    vertex = henka_authoring_mesh_get_vertex(mesh, 1U);
    HENKA_TEST_ASSERT(vertex != NULL);
    original_position = vertex->position;

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MOVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.state == SANDBOX3D_MODELING_OPERATOR_STATE_BEGIN);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_X) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.1f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.state == SANDBOX3D_MODELING_OPERATOR_STATE_PREVIEW);
    HENKA_TEST_ASSERT(session.preview_rebuild_count == 1U);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_geometry_revision(object) ==
        geometry_revision_before_preview);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &preview_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(preview_render_mesh != original_render_mesh);
    vertex = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->position.x, original_position.x, 0.0001f);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.1f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.preview_rebuild_count == 2U);
    vertex = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->position.x, original_position.x, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.state == SANDBOX3D_MODELING_OPERATOR_STATE_IDLE);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &preview_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(preview_render_mesh == original_render_mesh);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MOVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_X) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "x", 1U) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(strcmp(
        sandbox3d_modeling_operator_get_numeric_text(&session), "") == 0);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.1", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(
        sandbox3d_modeling_operator_get_numeric_text(&session), "0.1") == 0);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!session.numeric_active);
    HENKA_TEST_ASSERT(session.state == SANDBOX3D_MODELING_OPERATOR_STATE_PREVIEW);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(session.amount, 0.1f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    geometry_revision_after_commit =
        sandbox3d_authoring_object_get_geometry_revision(object);
    HENKA_TEST_ASSERT(geometry_revision_after_commit > geometry_revision_before_preview);
    vertex = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->position.x, original_position.x + 0.1f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_geometry_revision(object) >
        geometry_revision_after_commit);
    vertex = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->position.x, original_position.x, 0.0001f);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_MOVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_X) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.1f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    vertex = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->position.x, original_position.x + 0.1f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    vertex = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->position.x, original_position.x, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) != HENKA_SUCCESS);

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    bevel_counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.1f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == bevel_counts.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.1", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces > bevel_counts.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.1f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_SEAM_TOGGLE) ==
        HENKA_ERROR_INVALID_ARGUMENT);

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_authoring_mesh_edge_is_seam(
        sandbox3d_authoring_object_get_mesh(object), 1U));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_SEAM_TOGGLE) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_authoring_mesh_edge_is_seam(
        sandbox3d_authoring_object_get_mesh(object), 1U));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_authoring_mesh_edge_is_seam(
        sandbox3d_authoring_object_get_mesh(object), 1U));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_SEAM_TOGGLE) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_edge_is_seam(
        sandbox3d_authoring_object_get_mesh(object), 1U));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_authoring_mesh_edge_is_seam(
        sandbox3d_authoring_object_get_mesh(object), 1U));

    sandbox3d_authoring_object_destroy(object);
    henka_mesh_destroy(previous_mesh);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);
}

static void henka_test_sandbox3d_modeling_operator_loose_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_vertex_id loose_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id loose_edge_first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id loose_edge_second = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id loose_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_entity entity;

    config.application_name = "Henka Loose Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Loose Vertex Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){16U, 24U, 12U, 8U}, 1.0f, 1.0f, 1.0f,
        &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U,
        &loose_vertex_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U,
        &loose_edge_first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){3.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U,
        &loose_edge_second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, loose_edge_first, loose_edge_second, false, &loose_edge_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, loose_vertex_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices && after.edges == before.edges);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U &&
        after.edges == before.edges + 1U && after.faces == before.faces &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, loose_edge_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.edges == before.edges + 3U && after.faces == before.faces + 1U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_loose_vertex_batch_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id first_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Loose Vertex Batch Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Loose Vertex Batch Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 8U}, 1.0f, 1.0f, 1.0f,
        &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f},
        1U, &first_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){3.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f},
        2U, &second_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, first_id, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, second_id, true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.edges == before.edges + 2U && after.faces == before.faces &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void
henka_test_sandbox3d_modeling_operator_boundary_vertex_batch_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[8] = {0};
    henka_authoring_vertex_id first_face_vertices[4] = {0};
    henka_authoring_vertex_id second_face_vertices[4] = {0};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f},
        {4.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Boundary Vertex Batch Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Vertex Batch Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 4U}, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            index < 4U ? 1U : 2U, &vertices[index]) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 4U; ++index)
    {
        first_face_vertices[index] = vertices[index];
        second_face_vertices[index] = vertices[index + 4U];
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, first_face_vertices, 4U, 1U, false, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, second_face_vertices, 4U, 2U, false, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, vertices[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, vertices[4], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.faces == before.faces + 4U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void
henka_test_sandbox3d_modeling_operator_interior_vertex_batch_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id centers[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id rings[2][4];
    henka_authoring_vertex_id face_vertices[3];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t component;
    size_t index;

    memset(rings, 0, sizeof(rings));
    config.application_name = "Henka Interior Vertex Batch Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Interior Vertex Batch Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 16U}, &source) == HENKA_SUCCESS);
    for (component = 0U; component < 2U; ++component)
    {
        const float origin_x = component == 0U ? 0.0f : 4.0f;
        const henka_vec3 ring_positions[4] = {
            {origin_x + 1.0f, 0.0f, 0.0f}, {origin_x, 1.0f, 0.0f},
            {origin_x - 1.0f, 0.0f, 0.0f}, {origin_x, -1.0f, 0.0f}};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, (henka_vec3){origin_x, 0.0f, 0.0f},
            (henka_vec2){0.5f, 0.5f}, 7U, &centers[component]) == HENKA_SUCCESS);
        for (index = 0U; index < 4U; ++index)
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
                source, ring_positions[index], (henka_vec2){0.0f, 0.0f}, 7U,
                &rings[component][index]) == HENKA_SUCCESS);
        }
        for (index = 0U; index < 4U; ++index)
        {
            face_vertices[0] = centers[component];
            face_vertices[1] = rings[component][index];
            face_vertices[2] = rings[component][(index + 1U) % 4U];
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
                source, face_vertices, 3U, 7U, true, &face_id) == HENKA_SUCCESS);
        }
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, centers[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, centers[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.edges == before.edges && after.faces == before.faces &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.edges == before.edges && after.faces == before.faces);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void
henka_test_sandbox3d_modeling_operator_connected_interior_vertex_region_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[4][4] = {{0}};
    henka_authoring_vertex_id face_vertices[4];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t row;
    size_t column;

    config.application_name = "Henka Connected Interior Vertex Region Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Connected Interior Vertex Region Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){32U, 64U, 32U, 16U}, &source) == HENKA_SUCCESS);
    for (row = 0U; row < 4U; ++row)
    {
        for (column = 0U; column < 4U; ++column)
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
                source, (henka_vec3){(float)column, (float)row, 0.0f},
                (henka_vec2){(float)column / 3.0f, (float)row / 3.0f}, 13U,
                &vertices[row][column]) == HENKA_SUCCESS);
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
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
                source, face_vertices, 4U, 13U, true, &face_id) == HENKA_SUCCESS);
        }
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, vertices[1][1], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, vertices[1][2], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.faces == before.faces && henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.faces == before.faces);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_surface_vertex_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Surface Vertex Operator Extrude Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Surface Vertex Extrude");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(
        &session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(
        &session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U &&
        after.edges == before.edges + 3U && after.faces == before.faces + 2U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_connected_boundary_vertex_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Connected Boundary Vertex Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Connected Boundary Vertex Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 8U}, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 2U, true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.edges == before.edges + 3U && after.faces == before.faces + 1U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_boundary_edge_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_face* source_face;
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Boundary Edge Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Edge Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 8U}, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &source_face_id) == HENKA_SUCCESS);
    source_face = henka_authoring_mesh_get_face(source, source_face_id);
    HENKA_TEST_ASSERT(source_face != NULL && source_face->corner_count == 4U);
    source_edge_id = source_face->edges[0U];
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, source_edge_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.edges == before.edges + 3U && after.faces == before.faces + 1U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_interior_edge_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[6];
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
    henka_entity entity;

    config.application_name = "Henka Interior Edge Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Interior Edge Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 8U}, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 1U, vertices, 6U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &source_face_id) == HENKA_SUCCESS);
    {
        const henka_authoring_face* source_face =
            henka_authoring_mesh_get_face(source, source_face_id);
        HENKA_TEST_ASSERT(source_face != NULL && source_face->corner_count == 4U);
        source_edge_id = source_face->edges[1U];
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(source, source_edge_id) != NULL &&
        henka_authoring_mesh_get_edge(source, source_edge_id)->face_count == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, source_edge_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.edges == before.edges + 3U && after.faces == before.faces + 1U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_id) == HENKA_SUCCESS && selected_id == source_edge_id);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_id) == HENKA_SUCCESS && selected_id == source_edge_id);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.edges == before.edges + 3U && after.faces == before.faces + 1U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_closed_interior_edge_loop_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[16];
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id selected_edges[4];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Closed Interior Edge Loop Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Closed Interior Edge Loop Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){64U, 128U, 32U, 8U}, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 3U, 3U, vertices, 16U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 4U, &source_face_id) == HENKA_SUCCESS);
    {
        const henka_authoring_face* source_face =
            henka_authoring_mesh_get_face(source, source_face_id);
        HENKA_TEST_ASSERT(source_face != NULL && source_face->corner_count == 4U);
        for (index = 0U; index < 4U; ++index)
        {
            selected_edges[index] = source_face->edges[index];
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
                source, selected_edges[index]) != NULL &&
                henka_authoring_mesh_get_edge(source, selected_edges[index])->face_count == 2U);
        }
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    for (index = 0U; index < 4U; ++index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, selected_edges[index], index != 0U) == HENKA_SUCCESS);
    }
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 8U && after.faces == before.faces + 4U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 4U);
    for (index = 0U; index < 4U; ++index)
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, index, &selected_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), selected_id) != NULL);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 8U && after.faces == before.faces + 4U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_multi_face_closed_interior_edge_loop_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const size_t edge_vertices[8][2] = {
        {7U, 8U}, {8U, 9U}, {9U, 14U}, {14U, 19U},
        {19U, 18U}, {18U, 17U}, {17U, 12U}, {12U, 7U}};
    henka_authoring_vertex_id vertices[25];
    henka_authoring_edge_id selected_edges[8];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Multi-Face Closed Interior Edge Loop Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Multi-Face Closed Interior Edge Loop Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){64U, 128U, 64U, 8U}, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 4U, 4U, vertices, 25U) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
            source, (henka_authoring_vertex_id)edge_vertices[index][0],
            (henka_authoring_vertex_id)edge_vertices[index][1], &selected_edges[index]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(source, selected_edges[index])->face_count == 2U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, selected_edges[index], index != 0U) == HENKA_SUCCESS);
    }
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices && after.edges == before.edges &&
        after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 9U && after.faces == before.faces + 8U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 9U && after.faces == before.faces + 8U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_generalized_closed_interior_edge_fan_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const size_t edge_vertices[4][2] = {{7U, 12U}, {12U, 13U}, {12U, 17U}, {11U, 12U}};
    henka_authoring_vertex_id vertices[25];
    henka_authoring_edge_id selected_edges[4];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Generalized Closed Interior Edge Fan Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Generalized Closed Interior Edge Fan Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){96U, 192U, 96U, 8U}, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 4U, 4U, vertices, 25U) == HENKA_SUCCESS);
    for (index = 0U; index < 4U; ++index)
    {
        HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
            source, (henka_authoring_vertex_id)edge_vertices[index][0],
            (henka_authoring_vertex_id)edge_vertices[index][1], &selected_edges[index]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(source, selected_edges[index])->face_count == 2U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    for (index = 0U; index < 4U; ++index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, selected_edges[index], index != 0U) == HENKA_SUCCESS);
    }
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices && after.edges == before.edges &&
        after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 9U &&
        after.edges == before.edges + 16U && after.faces == before.faces + 8U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices && after.edges == before.edges &&
        after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 9U &&
        after.edges == before.edges + 16U && after.faces == before.faces + 8U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_boundary_edge_chain_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_face* source_face;
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Boundary Edge Chain Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Edge Chain Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 8U}, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &source_face_id) == HENKA_SUCCESS);
    source_face = henka_authoring_mesh_get_face(source, source_face_id);
    HENKA_TEST_ASSERT(source_face != NULL && source_face->corner_count == 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, source_face->edges[3U], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, source_face->edges[0U], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 3U &&
        after.edges == before.edges + 5U && after.faces == before.faces + 2U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 3U &&
        after.edges == before.edges + 5U && after.faces == before.faces + 2U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_closed_boundary_edge_chain_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_face* source_face;
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Closed Boundary Edge Chain Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Closed Boundary Edge Chain Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 8U}, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &source_face_id) == HENKA_SUCCESS);
    source_face = henka_authoring_mesh_get_face(source, source_face_id);
    HENKA_TEST_ASSERT(source_face != NULL && source_face->corner_count == 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    for (index = 0U; index < source_face->corner_count; ++index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, source_face->edges[index], index != 0U) == HENKA_SUCCESS);
    }
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 8U && after.faces == before.faces + 4U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 8U && after.faces == before.faces + 4U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_multi_boundary_edge_extrude(void)
{
    const henka_vec3 positions[8] = {
        {-1.5f, -1.0f, 0.0f}, {-0.5f, -1.0f, 0.0f}, {-0.5f, 0.0f, 0.0f},
        {-1.5f, 0.0f, 0.0f}, {1.5f, -1.0f, 0.0f}, {2.5f, -1.0f, 0.0f},
        {2.5f, 0.0f, 0.0f}, {1.5f, 0.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id selected_edges[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Multi-Boundary Edge Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Multi-Boundary Edge Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){32U, 64U, 16U, 8U}, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 2U; ++index)
    {
        const henka_authoring_face* face;
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face_vertices[index], 4U, 0U, true, &face_ids[index]) == HENKA_SUCCESS);
        face = henka_authoring_mesh_get_face(source, face_ids[index]);
        HENKA_TEST_ASSERT(face != NULL && face->edges[0U] != HENKA_AUTHORING_INVALID_ID);
        if (index == 0U)
        {
            selected_edges[0] = face->edges[0U];
            selected_edges[1] = face->edges[1U];
        }
        else
        {
            selected_edges[2] = face->edges[0U];
        }
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[2], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 5U &&
        after.edges == before.edges + 8U && after.faces == before.faces + 3U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 5U &&
        after.edges == before.edges + 8U && after.faces == before.faces + 3U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_connected_interior_edge_extrude(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[8];
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Connected Interior Edge Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Connected Interior Edge Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 3U, 1U, vertices, 8U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[1U], vertices[5U], &selected_edges[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[2U], vertices[6U], &selected_edges[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 6U && after.faces == before.faces + 2U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 6U && after.faces == before.faces + 2U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_disjoint_interior_edge_extrude(void)
{
    const henka_vec3 positions[12] = {
        {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {-1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 1.0f, 0.0f},
        {3.0f, 1.0f, 0.0f}, {5.0f, 0.0f, 0.0f}, {5.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id faces[4][4] = {
        {1U, 2U, 3U, 4U}, {2U, 5U, 6U, 3U},
        {7U, 8U, 9U, 10U}, {8U, 11U, 12U, 9U}};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Disjoint Interior Edge Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Disjoint Interior Edge Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){32U, 64U, 16U, 8U}, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 12U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 4U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, faces[index], 4U, 7U, true,
            &(henka_authoring_face_id){HENKA_AUTHORING_INVALID_ID}) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, 2U, 3U, &selected_edges[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, 8U, 9U, &selected_edges[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 6U && after.faces == before.faces + 2U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 6U && after.faces == before.faces + 2U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_multi_path_interior_edge_extrude(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[16];
    henka_authoring_edge_id selected_edges[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Multi-Path Interior Edge Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Multi-Path Interior Edge Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 7U, 1U, vertices, 16U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[1U], vertices[9U], &selected_edges[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[2U], vertices[10U], &selected_edges[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[4U], vertices[12U], &selected_edges[2]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[5U], vertices[13U], &selected_edges[3]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[2], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[3], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 8U &&
        after.edges == before.edges + 12U && after.faces == before.faces + 4U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 8U &&
        after.edges == before.edges + 12U && after.faces == before.faces + 4U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_face_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Face Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Face Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &(henka_authoring_mesh_desc){32U, 64U, 32U, 8U}, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.25", 4U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.faces > before.faces &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    {
        uint32_t selected_face_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_face_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected_face_id != face_id);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object),
            (henka_authoring_face_id)selected_face_id) != NULL);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    {
        uint32_t selected_face_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_face_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected_face_id == face_id);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.faces > before.faces);
    {
        uint32_t selected_face_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_face_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected_face_id != face_id);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object),
            (henka_authoring_face_id)selected_face_id) != NULL);
    }

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_face_region_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Face Region Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Face Region Extrude Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){32U, 64U, 32U, 8U},
        2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 3U, true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_extrude_selected_faces(
        object, 0.25f) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 6U &&
        after.edges == before.edges + 12U &&
        after.faces == before.faces + 6U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    for (index = 0U; index < after.edges; ++index)
    {
        henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_edge* edge;
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge_id_at(
            sandbox3d_authoring_object_get_mesh(object), index, &edge_id) == HENKA_SUCCESS);
        edge = henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), edge_id);
        HENKA_TEST_ASSERT(edge != NULL && edge->face_count <= 2U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_sparse_face_region_extrude(void)
{
    const henka_authoring_mesh_desc desc={32U,64U,32U,8U};
    const henka_vec3 positions[]={
        {0,0,0},{1,0,0},{2,0,0},{0,1,0},{1,1,0},{2,1,0},
        {4,0,0},{5,0,0},{4,1,0}};
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    sandbox3d_modeling_operator_session session={0};
    henka_authoring_vertex_id v[9];
    henka_authoring_face_id removed=0U, first=0U, second=0U, hole=0U;
    config.application_name="Sparse Face Region Extrusion";
    config.window_width=320; config.window_height=240; config.window_start_hidden=true;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Sparse face region");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    for (size_t i=0U;i<9U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source,positions[i],(henka_vec2){0,0},0U,&v[i])==HENKA_SUCCESS);
    const henka_authoring_vertex_id loose[]={v[6],v[7],v[8]};
    const henka_authoring_vertex_id f0[]={v[0],v[1],v[4],v[3]};
    const henka_authoring_vertex_id f1[]={v[1],v[2],v[5],v[4]};
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,loose,3U,0U,false,&removed)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,f0,4U,0U,false,&first)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,f1,4U,0U,false,&second)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_remove_face(source,removed)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(source,0U,&hole)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine,scene,entity,source,8U,&object)==HENKA_SUCCESS);
    for (size_t route=0U;route<2U;++route)
    {
        sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,second,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,first,true)==HENKA_SUCCESS);
        if(route==0U)
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_extrude_selected_faces(object,.5f)==HENKA_SUCCESS);
        else
        {
            HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
                &session,object,SANDBOX3D_MODELING_OPERATOR_EXTRUDE)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,.5f,false,false)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(object)).faces==2U);
            HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
                &session,object,SANDBOX3D_MODELING_OPERATOR_EXTRUDE)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,.5f,false,false)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session)==HENKA_SUCCESS);
        }
        const henka_authoring_mesh* edited=sandbox3d_authoring_object_get_mesh(object);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(edited).faces==10U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object)==2U);
        uint32_t caps[2]={0U,0U};
        for(size_t i=0U;i<2U;++i)
        {
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(object,i,&caps[i])==HENKA_SUCCESS);
            const henka_authoring_face* face=henka_authoring_mesh_get_face(edited,caps[i]);
            HENKA_TEST_ASSERT(face!=NULL&&face->corner_count==4U);
            for(size_t corner=0U;corner<face->corner_count;++corner)
            {
                const henka_authoring_vertex* vertex=henka_authoring_mesh_get_vertex(edited,face->vertices[corner]);
                HENKA_TEST_ASSERT(vertex!=NULL);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->position.z,.5f,.0001f);
            }
        }
        HENKA_TEST_ASSERT(caps[0]!=caps[1]);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==2U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(sandbox3d_authoring_object_get_mesh(object),caps[0])!=NULL);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(sandbox3d_authoring_object_get_mesh(object),caps[1])!=NULL);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    }
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_sculpt_quad_preview(void)
{
    const size_t live=henka_memory_get_allocation_count();
    henka_engine_config config={0};
    config.application_name="Henka polygon sculpt preview";
    config.asset_base_path=".";
    config.window_width=320; config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    henka_entity entity=HENKA_INVALID_ENTITY;
    henka_authoring_vertex_id ids[9];
    const henka_authoring_mesh_desc desc={9,12,4,4};
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source,2,2,ids,9)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine,scene,source,"Editable quad surface",&entity,&object)==HENKA_SUCCESS);
    sandbox3d_sculpt_capture stroke={0};
    stroke.active=true;
    stroke.owner=entity;
    stroke.revision=sandbox3d_authoring_object_get_geometry_revision(object);
    stroke.bounds=(henka_viewport){0,0,320,240};
    stroke.camera=henka_camera_create_perspective(1.0f,320.f/240.f,.01f,100.f);
    stroke.camera.position=(henka_vec3){1,-3,.5f};
    HENKA_TEST_ASSERT(henka_camera_look_at(&stroke.camera,(henka_vec3){1,0,1}));
    stroke.brush=(henka_authoring_sculpt_dab){HENKA_AUTHORING_SCULPT_INFLATE,
        {0,0,0},.75f,.1f,{0,0,0},true};
    stroke.admitted=henka_authoring_mesh_sculpt_capacity(source);
    const henka_vec2 a={160,120}, b={181,120};
    HENKA_TEST_ASSERT(sandbox3d_sculpt_segment(&stroke,object,a,a,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.live);
    sandbox3d_sculpt_accept_frame(&stroke);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_segment(&stroke,object,a,b,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.live && stroke.count>0);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),ids[4])->position.y==0);
    const float edited=henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_display_mesh(object),ids[4])->position.y;
    HENKA_TEST_ASSERT(edited<-.1f);
    /* Save is independent of Apply and cannot consume or replace a live stroke. */
    char name[128],preset[160];
    FILE* lock=henka_test_reserve_authoring_fixture("quad","lock",name,sizeof(name));
    HENKA_TEST_ASSERT(lock && fclose(lock)==0);
    const int length=snprintf(preset,sizeof(preset),"%s.hmrp",name);
    HENKA_TEST_ASSERT(length>0 && (size_t)length<sizeof(preset));
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_sculpt_preset(object,".","../escape")==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_sculpt_preset(object,".",name)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_sculpt_preset(object,".",name)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_sculpt_preview(object));
    henka_authoring_morph_set* set=NULL;
    henka_authoring_morph_selection* weights=NULL;
    size_t count=0U;
    HENKA_TEST_ASSERT(henka_authoring_morph_preset_load(preset,&set,&weights,&count)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(count==1U && weights[0].value==1.f);
    henka_authoring_mesh* restored=NULL;
    HENKA_TEST_ASSERT(henka_authoring_morph_set_evaluate(set,weights,count,&restored)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(restored).faces==4U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(restored,ids[4])->position.y==edited);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(henka_authoring_morph_set_get_rest(set),ids[4])->position.y==0.f);
    henka_authoring_mesh_destroy(restored);
    henka_authoring_morph_set_destroy(set);
    henka_free(weights);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt_preset(object,".",name)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt_preset(object,".","../escape")==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt_preset(object,".",name)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_sculpt_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_display_mesh(object),ids[4])->position.y==edited);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),ids[4])->position.y==0.f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    const henka_authoring_mesh* result=sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(result).faces==4);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(result,ids[4])->position.y==edited);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt_preset(object,".",name)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(remove(preset)==0 && remove(name)==0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),ids[4])->position.y==0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),ids[4])->position.y==edited);
    sandbox3d_sculpt_finish(&stroke);
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==live);
}

static void henka_test_sandbox3d_sculpt_symmetry_preview(void)
{
    henka_engine_config config={0};
    config.application_name="Henka symmetric sculpt preview";
    config.asset_base_path=".";
    config.window_width=320;
    config.window_height=240;
    config.window_start_hidden=true;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Symmetric source");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){16U,32U,16U,8U},2,2,2,&source)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(engine,scene,entity,source,8U,&object)==HENKA_SUCCESS);
    henka_authoring_vertex_id positive=0U,negative=0U;
    for(size_t i=0U;i<8U;++i)
    {
        henka_authoring_vertex_id id;
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(source,i,&id)==HENKA_SUCCESS);
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,id)->position;
        if(p.x==1.0f&&p.y==1.0f&&p.z==1.0f)positive=id;
        if(p.x== -1.0f&&p.y==1.0f&&p.z==1.0f)negative=id;
    }
    HENKA_TEST_ASSERT(positive&&negative);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,positive,false)==HENKA_SUCCESS);
    henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_GRAB,{1,1,1},.7f,1.0f,{0,0,.1f},false};
    henka_authoring_sculpt_report report={0};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_selected_sculpt_with_symmetry(object,&dab,
        HENKA_AUTHORING_SCULPT_SYMMETRY_X,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(report.changed_vertices==2U&&report.applied_dabs==1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_sculpt_preview(object));
    const henka_authoring_mesh* display=sandbox3d_authoring_object_get_display_mesh(object);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(display,positive)->position.z,1.1f,1e-6f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(display,negative)->position.z,1.1f,1e-6f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),negative)->position.z,1.0f,0);
    dab.center.z=1.1f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_extend_sculpt(object,&dab,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(report.changed_vertices==2U);
    display=sandbox3d_authoring_object_get_display_mesh(object);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(display,positive)->position.z,1.2f,1e-6f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(display,negative)->position.z,1.2f,1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),negative)->position.z,1.0f,0);
    dab.center.z=1.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt_with_symmetry(object,&dab,1U,
        HENKA_AUTHORING_SCULPT_SYMMETRY_X,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),negative)->position.z,1.1f,1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),negative)->position.z,1.0f,0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),negative)->position.z,1.1f,1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,positive,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,negative,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_selected_sculpt_with_symmetry(object,&dab,
        HENKA_AUTHORING_SCULPT_SYMMETRY_X,&report)==HENKA_SUCCESS);
    /* Both selected vertices belong to the same exact reflected orbit. */
    HENKA_TEST_ASSERT(report.applied_dabs==1U&&report.changed_vertices==2U);
    display=sandbox3d_authoring_object_get_display_mesh(object);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(display,negative)->position.z,1.1f,1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt(object,&dab,1U,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(report.changed_vertices==1U); /* symmetry must not leak */
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);henka_scene_destroy(scene);henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_sculpt_preview(void)
{
    henka_engine_config config={0};
    config.application_name="Henka sculpt brush regression";
    config.asset_base_path=".";
    config.window_width=320;
    config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Sculpt source");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){16U,32U,16U,8U},&source)==HENKA_SUCCESS);
    henka_authoring_vertex_id ids[3];
    const henka_vec3 positions[3]={{0,0,0},{1,0,0},{0,1,0}};
    const henka_vec2 uvs[3]={{0,0},{1,0},{0,1}};
    for (size_t i=0U;i<3U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,positions[i],uvs[i],
            0U,&ids[i])==HENKA_SUCCESS);
    henka_authoring_face_id face;
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,ids,3U,0U,true,&face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine,scene,entity,source,8U,&object)==HENKA_SUCCESS);
    henka_vec3 hit={0};
    henka_ray ray={.origin={0.25f,0.25f,1},.direction={0,0,-2}};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_surface_point(object,ray,2,&hit)==HENKA_SUCCESS);
    henka_vec2 projected={0};
    HENKA_TEST_ASSERT(sandbox3d_authoring_surface_uv(object,ray,2,&projected)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.x,0.25f,1e-6f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.y,0.25f,1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_surface_uv(object,ray,0.5f,&projected)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.y,0.25f,1e-6f);
    sandbox3d_paint* surface = sandbox3d_authoring_paint(object);
    const henka_entity cover=henka_scene_create_entity_named(scene,"Brush blocker");
    henka_mesh* cover_mesh=NULL;
    henka_transform cover_transform=henka_transform_identity();
    cover_transform.position=(henka_vec3){0.25f,0.25f,0.5f};
    cover_transform.scale=(henka_vec3){0.3f,0.3f,0.1f};
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine,&cover_mesh)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,cover,cover_transform)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene,cover,cover_mesh)==HENKA_SUCCESS);
    henka_shader* cover_shader=NULL;
    henka_material cover_material=henka_material_default();
    HENKA_TEST_ASSERT(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&cover_shader)==HENKA_SUCCESS);
    cover_material.shader=cover_shader;
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,cover,cover_material)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_project_ink(object,ray,2,3)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(surface->image.pixel[47][16]==0);
    HENKA_TEST_ASSERT(!sandbox3d_paint_move_history(surface,true));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_sculpt_hit(object,ray,2,&hit)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_pick_face(object,ray,2)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(sandbox3d_authoring_surface_uv(object,ray,2,&projected)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.y,0.25f,1e-6f);
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene,cover,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_sculpt_hit(object,ray,2,&hit)==HENKA_SUCCESS);
    henka_scene_destroy_entity(scene,cover);
    henka_mesh_destroy(cover_mesh);
    HENKA_TEST_ASSERT(sandbox3d_authoring_project_ink(object,ray,2,3)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(surface->image.pixel[47][16]==3);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(surface,true));
    HENKA_TEST_ASSERT(surface->image.pixel[47][16]==0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_project_ink(object,ray,0.5f,4)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(surface,false));
    HENKA_TEST_ASSERT(surface->image.pixel[47][16]==3);
    surface->fill_mode=true;
    HENKA_TEST_ASSERT(sandbox3d_authoring_project_ink(object,ray,2,7)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(surface->image.pixel[47][16]==7 && surface->image.pixel[47][15]==0);
    surface->fill_mode=false;
    sandbox3d_projection_stroke stroke={0};
    surface->radius=2;
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stroke,object,ray,2,5)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.candidate.pixel[45][16]==5 && stroke.candidate.pixel[45][17]==0);
    surface->radius=1;
    HENKA_TEST_ASSERT(sandbox3d_projection_commit(&stroke,object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(surface->image.pixel[45][16]==0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_project_ink(object,ray,2,5)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(surface->image.pixel[46][16]==5 && surface->image.pixel[45][16]==0);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(surface,true));
    surface->radius=0;
    henka_camera brush=henka_camera_create_perspective(1.0f,320.f/240.f,.01f,100.f);
    brush.position=(henka_vec3){.25f,.25f,1};
    HENKA_TEST_ASSERT(henka_camera_look_at(&brush,(henka_vec3){.25f,.25f,0}));
    const henka_vec2 center={160,120}, outside_mesh={310,120};
    HENKA_TEST_ASSERT(sandbox3d_projection_segment(&stroke,object,&brush,320,240,center,center,9)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_projection_segment(&stroke,object,&brush,320,240,center,outside_mesh,9)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!stroke.connected && stroke.candidate.pixel[47][36]==9 && surface->image.pixel[47][36]==0);
    HENKA_TEST_ASSERT(sandbox3d_projection_commit(&stroke,object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(surface->image.pixel[47][36]==9 && sandbox3d_paint_move_history(surface,true));
    HENKA_TEST_ASSERT(surface->image.pixel[47][36]==0);
    /* A second island beyond a gap must receive ink without a UV chord. */
    henka_authoring_vertex_id island[3];
    const henka_vec3 island_positions[3]={{.8f,0,0},{1,0,0},{.8f,1,0}};
    for (size_t k=0;k<3;++k)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,island_positions[k],
            (henka_vec2){.9f,.9f},0U,&island[k])==HENKA_SUCCESS);
    henka_authoring_face_id island_face;
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,island,3U,0U,true,&island_face)==HENKA_SUCCESS);
    sandbox3d_authoring_object* islands=NULL;
    const henka_entity target=henka_scene_create_entity_named(scene,"Separated UV islands");
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(engine,scene,target,source,8U,&islands)==HENKA_SUCCESS);
    /* Replacing an empty layer can retain both its index and every pixel. */
    sandbox3d_paint* stack=sandbox3d_authoring_paint(islands);
    sandbox3d_projection_stroke stale_paint={0};
    HENKA_TEST_ASSERT(sandbox3d_layer_change(stack,SANDBOX3D_LAYER_ADD)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stale_paint,islands,ray,2,5)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(stack,SANDBOX3D_LAYER_DELETE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(stack,SANDBOX3D_LAYER_ADD)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_projection_commit(&stale_paint,islands)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_active_tile(stack)->pixel[47][16]==0);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(stack,SANDBOX3D_LAYER_DELETE)==HENKA_SUCCESS);
    sandbox3d_projection_stroke drag={0};
    HENKA_TEST_ASSERT(sandbox3d_projection_segment(&drag,islands,&brush,320,240,center,center,5)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_projection_segment(&drag,islands,&brush,320,240,center,outside_mesh,5)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(drag.connected && drag.candidate.pixel[6][57]==5 && drag.candidate.pixel[47][36]==5);
    for (size_t column=0;column<SANDBOX3D_TILE;++column)
        HENKA_TEST_ASSERT(drag.candidate.pixel[25][column]==0);
    HENKA_TEST_ASSERT(sandbox3d_projection_segment(&drag,islands,&brush,320,240,outside_mesh,
        (henka_vec2){NAN,120},5)==HENKA_ERROR_INVALID_ARGUMENT);
    sandbox3d_authoring_object_destroy(islands);
    henka_transform before_stamp;
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene,entity,&before_stamp)==HENKA_SUCCESS);
    henka_transform shifted=before_stamp;
    shifted.position.x+=0.125f;
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stroke,object,ray,2,9)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entity,shifted)==HENKA_SUCCESS);
    const uint64_t paint_before_move=surface->edit_revision;
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stroke,object,ray,2,9)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_projection_commit(&stroke,object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(surface->edit_revision==paint_before_move && surface->image.pixel[47][16]==7);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entity,before_stamp)==HENKA_SUCCESS);
    henka_ray moved=ray;
    moved.origin.x=0.5f;
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stroke,object,ray,2,8)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stroke,object,moved,2,8)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.candidate.pixel[47][24]==8 && surface->image.pixel[47][24]==0);
    HENKA_TEST_ASSERT(sandbox3d_projection_commit(&stroke,object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(surface->image.pixel[47][24]==8 && surface->image.pixel[47][32]==8);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(surface,true));
    HENKA_TEST_ASSERT(surface->image.pixel[47][16]==7 && surface->image.pixel[47][32]==0);
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stroke,object,ray,2,9)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stroke,object,ray,0.5f,9)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stroke,object,moved,2,9)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.candidate.pixel[47][24]==0);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(surface,false));
    HENKA_TEST_ASSERT(sandbox3d_projection_commit(&stroke,object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(surface->image.pixel[47][24]==8);
    HENKA_TEST_ASSERT(sandbox3d_projection_sample(&stroke,object,ray,2,9)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0);
    const henka_result failed_stamp=sandbox3d_projection_commit(&stroke,object);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed_stamp==HENKA_ERROR_OUT_OF_MEMORY && surface->image.pixel[47][16]==8);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.x,0.25f,1e-6f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.y,0.25f,1e-6f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.z,0,1e-6f);
    ray.origin.x=2;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_surface_point(object,ray,2,&hit)!=HENKA_SUCCESS);
    henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_INFLATE,
        {0,0,0},0.5f,0.1f,{0,0,0},true};
    henka_authoring_sculpt_report report;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt(object,&dab,1U,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(report.changed_vertices==0U && !sandbox3d_authoring_object_has_preview(object));
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    sandbox3d_sculpt_capture capture={0};
    capture.active=true;
    capture.owner=entity;
    capture.revision=sandbox3d_authoring_object_get_geometry_revision(object);
    capture.camera=brush;
    capture.bounds=(henka_viewport){.width=320,.height=240};
    capture.admitted=henka_authoring_mesh_sculpt_capacity(source);
    capture.brush=(henka_authoring_sculpt_dab){HENKA_AUTHORING_SCULPT_GRAB,
        {0,0,0},.18f,.25f,{0,0,.02f},false};
    const henka_vec2 from={110,170},to={235,170};
    /* A selected owner may be beyond the actual camera frustum even though
     * its source remains editable. A screen brush must not reach through
     * near/far clipping. The raw programmatic ray API remains unbounded. */
    const henka_camera original_camera=capture.camera;
    henka_ray historical_ray={0};
    henka_vec3 old_center={0};
    capture.camera.far_plane=0.5f;
    HENKA_TEST_ASSERT(henka_camera_screen_point_to_ray(&capture.camera,320,240,from,&historical_ray)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_sculpt_hit(object,historical_ray,FLT_MAX,&old_center)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_segment(&capture,object,from,from,false)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(!capture.live && !capture.count && !sandbox3d_authoring_object_has_preview(object));
    capture.camera=original_camera;capture.camera.near_plane=1.5f;
    HENKA_TEST_ASSERT(sandbox3d_sculpt_segment(&capture,object,from,from,false)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(!capture.live && !capture.count && !sandbox3d_authoring_object_has_preview(object));
    capture.camera=original_camera;
    sandbox3d_projection_stroke clipped_paint={0};
    henka_camera clipped_camera=brush;clipped_camera.far_plane=0.5f;
    HENKA_TEST_ASSERT(sandbox3d_projection_segment(&clipped_paint,object,&clipped_camera,320,240,from,from,5)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(!clipped_paint.active);
    clipped_camera=brush;clipped_camera.near_plane=1.5f;
    HENKA_TEST_ASSERT(sandbox3d_projection_segment(&clipped_paint,object,&clipped_camera,320,240,from,from,5)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(!clipped_paint.active);
    henka_camera ortho_camera=henka_camera_create_orthographic(1.0f,320.0f/240.0f,0.01f,0.5f);
    ortho_camera.position=brush.position;
    HENKA_TEST_ASSERT(henka_camera_look_at(&ortho_camera,(henka_vec3){.25f,.25f,0}));
    capture.camera=ortho_camera;
    const henka_vec2 brush_center={160,120};
    HENKA_TEST_ASSERT(sandbox3d_sculpt_segment(&capture,object,brush_center,brush_center,false)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(!capture.live && !capture.count && !sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_projection_segment(&clipped_paint,object,&ortho_camera,320,240,brush_center,brush_center,5)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(!clipped_paint.active);
    ortho_camera.far_plane=100.0f;ortho_camera.near_plane=1.5f;capture.camera=ortho_camera;
    HENKA_TEST_ASSERT(sandbox3d_sculpt_segment(&capture,object,brush_center,brush_center,false)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(!capture.live && !capture.count && !sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_projection_segment(&clipped_paint,object,&ortho_camera,320,240,brush_center,brush_center,5)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(!clipped_paint.active);
    capture.camera=original_camera;
    HENKA_TEST_ASSERT(sandbox3d_sculpt_segment(&capture,object,from,from,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(capture.live && capture.count==1);
    const henka_authoring_mesh* prior=sandbox3d_authoring_object_get_display_mesh(object);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_segment(&capture,object,from,(henka_vec2){310,10},true)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(capture.count==1 && sandbox3d_authoring_object_get_display_mesh(object)==prior);
    henka_memory_test_fail_after(0);
    const henka_result segment_failed=sandbox3d_sculpt_segment(&capture,object,from,to,false);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(segment_failed==HENKA_ERROR_OUT_OF_MEMORY && capture.count==1);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_display_mesh(object)==prior);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_segment(&capture,object,from,to,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(capture.count>10 && capture.live);
    for (size_t k=1;k<capture.count;k++)
    {
        const henka_vec3 a=capture.samples[k-1].center,b=capture.samples[k].center;
        HENKA_TEST_ASSERT(b.x>a.x && b.x-a.x<0.051f && b.y>0 && b.z>=0);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),ids[0])->position.z==0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    sandbox3d_sculpt_finish(&capture);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,ids[0],false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,ids[1],true)==HENKA_SUCCESS);
    henka_authoring_sculpt_dab ridge={HENKA_AUTHORING_SCULPT_RIDGE,
        {9,9,9},0.5f,0.5f,{0,0,0},false};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_selected_sculpt(object,&ridge,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(report.changed_vertices==2U && report.applied_dabs==2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_selected_sculpt(object,&ridge,NULL)==HENKA_ERROR_INVALID_STATE);
    for (size_t i=0;i<3U;++i)
    {
        const henka_vec3 pos=henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_display_mesh(object),ids[i])->position;
        /* The second dab follows the first displaced triangle's normal. */
        const float expected=i==0U ? 0.0625f : (i==1U ? 0.0625f/sqrtf(1.0078125f) : 0.0f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(pos.z,expected,1e-6f);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    for (size_t i=0;i<3U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object),ids[i])->position.z==0.0f);
    dab.preserve_features=false;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt(object,&dab,1U,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(report.changed_vertices==1U && sandbox3d_authoring_object_has_sculpt_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt(object,&dab,1U,NULL)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),ids[0])->position.z==0.0f);
    HENKA_TEST_ASSERT(fabsf(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),ids[0])->position.z-0.1f)<1e-6f);
    ray.origin.x = 0.25f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_surface_point(object,ray,2,&hit)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_sculpt_hit(object,ray,2,&hit)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.z,0.05f,1e-6f);
    henka_authoring_sculpt_dab follow = {HENKA_AUTHORING_SCULPT_GRAB,
        {0,0,0.1f},0.5f,1.0f,{0,0,0.1f},false};
    const uint64_t start_revision = sandbox3d_authoring_object_get_geometry_revision(object);
    const size_t live_before = henka_memory_get_allocation_count();
    henka_memory_test_fail_after(0);
    const henka_result failed_refresh = sandbox3d_authoring_object_extend_sculpt(object,&follow,&report);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed_refresh==HENKA_ERROR_OUT_OF_MEMORY && report.applied_dabs==0);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==live_before);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_sculpt_hit(object,ray,2,&hit)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.z,0.05f,1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_extend_sculpt(object,&follow,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(report.applied_dabs==1 && report.changed_vertices==1);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_sculpt_hit(object,ray,2,&hit)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.z,0.10f,1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==start_revision);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),ids[0])->position.z==0.0f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_sculpt_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_sculpt(object,&dab,1U,NULL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_sculpt_preview(object));
    HENKA_TEST_ASSERT(fabsf(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),ids[0])->position.z-0.1f)<1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),ids[0])->position.z==0.0f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(fabsf(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),ids[0])->position.z-0.1f)<1e-6f);
    /* Continue through a real mixed-operation lifecycle on this same
     * sculpted mesh. Array must consume the committed sculpt result;
     * material and UV edits must survive independent history and HAMS I/O. */
    henka_authoring_modifier array = {0};
    array.type = HENKA_AUTHORING_MODIFIER_ARRAY;
    array.enabled = true;
    array.copies = 2U;
    array.offset.x = 3.0f;
    henka_authoring_modifier_report modifier_report;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_modifiers(
        object, &array, 1U, &modifier_report) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(modifier_report.evaluated.faces == 2U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object) == HENKA_SUCCESS);
    const henka_authoring_mesh* committed = sandbox3d_authoring_object_get_mesh(object);
    henka_authoring_vertex_id first;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(committed, 0U, &first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(committed, first)->position.z, 0.1f, 0.000001f);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(committed, 0U, &face) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, face, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_region(object, 17U) == HENKA_SUCCESS);
    committed = sandbox3d_authoring_object_get_mesh(object);
    const henka_vec2 before_uv = henka_authoring_mesh_get_face(committed, face)->uvs[0];
    sandbox3d_modeling_operator_session session = {0};
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_AUTO) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session, 0.01f, false, false) == HENKA_SUCCESS);
    const henka_authoring_mesh* visible = sandbox3d_authoring_object_get_display_mesh(object);
    const henka_vec2 packed_uv = henka_authoring_mesh_get_face(visible, face)->uvs[0];
    HENKA_TEST_ASSERT(packed_uv.x > 0.0f && packed_uv.x < 1.0f &&
        packed_uv.y > 0.0f && packed_uv.y < 1.0f);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(visible, face)->material_region == 17U);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    const henka_authoring_face* restored = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face);
    HENKA_TEST_ASSERT(restored != NULL && restored->material_region == 17U);
    HENKA_TEST_ASSERT(restored->uvs[0].x == before_uv.x && restored->uvs[0].y == before_uv.y);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    restored = henka_authoring_mesh_get_face(sandbox3d_authoring_object_get_mesh(object), face);
    HENKA_TEST_ASSERT(restored != NULL && restored->material_region == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    committed = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(committed).faces == 1U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(committed, ids[0])->position.z, 0.1f, 0.000001f);
    for (size_t i = 0U; i < 3U; ++i)
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    committed = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(committed).faces == 2U);
    restored = henka_authoring_mesh_get_face(committed, face);
    HENKA_TEST_ASSERT(restored != NULL && restored->material_region == 17U);
    HENKA_TEST_ASSERT(restored->uvs[0].x == packed_uv.x && restored->uvs[0].y == packed_uv.y);

    char path[160];
    FILE* reservation = henka_test_reserve_authoring_fixture(
        "henka_sandbox3d_sculpt_modifier_uv", "hams", path, sizeof(path));
    HENKA_TEST_ASSERT(reservation != NULL);
    HENKA_TEST_ASSERT(fclose(reservation) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(object, path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(object, path) == HENKA_SUCCESS);
    committed = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(committed).faces == 2U);
    restored = henka_authoring_mesh_get_face(committed, face);
    HENKA_TEST_ASSERT(restored != NULL && restored->material_region == 17U);
    HENKA_TEST_ASSERT(restored->uvs[0].x == packed_uv.x && restored->uvs[0].y == packed_uv.y);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(committed, first)->position.z, 0.1f, 0.000001f);
    HENKA_TEST_ASSERT(remove(path) == 0);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_harmonic_uv_preview(void)
{
    henka_engine_config config={0};
    config.application_name="Henka harmonic UV regression";
    config.window_width=320;config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    sandbox3d_modeling_operator_session session={0};
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Curved UV chart");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&(henka_authoring_mesh_desc){32U,64U,32U,8U},&source)==HENKA_SUCCESS);
    const henka_vec3 p[5]={{0,0,0.4f},{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}};
    henka_authoring_vertex_id ids[5];
    henka_authoring_face_id faces[4];
    for (size_t i=0U;i<5U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,p[i],
            (henka_vec2){(p[i].x+1.0f)*0.5f,(p[i].y+1.0f)*0.5f},0U,&ids[i])==HENKA_SUCCESS);
    for (size_t i=0U;i<4U;++i)
    {
        const henka_authoring_vertex_id tri[3]={ids[0],ids[i+1U],ids[1U+(i+1U)%4U]};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,tri,3U,0U,true,&faces[i])==HENKA_SUCCESS);
    }
    for (size_t i=0U;i<64U;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_hard(source,id,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_seam(source,id,false)==HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(engine,scene,entity,source,8U,&object)==HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,faces[0],false)==HENKA_SUCCESS);
    const henka_vec2 original=henka_authoring_mesh_get_face(source,faces[0])->uvs[1];
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(&session,object,
        SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_HARMONIC)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,0.02f,false,false)==HENKA_SUCCESS);
    const henka_vec2 uv=henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_display_mesh(object),faces[0])->uvs[1];
    HENKA_TEST_ASSERT(fabsf(uv.x-original.x)>0.1f);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),faces[0])->uvs[1].x==original.x);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(&session,object,
        SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_HARMONIC)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,0.02f,false,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),faces[0])->uvs[1].x==uv.x);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),faces[0])->uvs[1].x==original.x);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),faces[0])->uvs[1].x==uv.x);
    const henka_vec2 center=henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),faces[0])->uvs[0];
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(&session,object,
        SANDBOX3D_MODELING_OPERATOR_UV_COMPONENT_MOVE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_uv_component(&session,3U,false,false,
        (henka_vec2){0.025f,0})==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_uv_component(&session,0U,false,false,
        (henka_vec2){0.025f,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,0,false,false)==HENKA_SUCCESS);
    const henka_vec2 moved=henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_display_mesh(object),faces[0])->uvs[0];
    HENKA_TEST_ASSERT_FLOAT_CLOSE(moved.x,center.x+0.025f,0.00001f);
    for (size_t i=0U;i<4U;++i)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_display_mesh(object),faces[i])->uvs[0].x==moved.x);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object),faces[i])->uvs[0].x==center.x);
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),faces[0])->uvs[0].x==center.x);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),faces[1])->uvs[0].x==moved.x);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(&session,object,
        SANDBOX3D_MODELING_OPERATOR_UV_COMPONENT_MOVE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_uv_component(&session,0U,false,true,
        (henka_vec2){0.025f,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,0,false,false)==HENKA_SUCCESS);
    const henka_authoring_edge_id seam=henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),faces[0])->edges[0];
    HENKA_TEST_ASSERT(henka_authoring_mesh_edge_is_seam(
        sandbox3d_authoring_object_get_display_mesh(object),seam));
    HENKA_TEST_ASSERT(!henka_authoring_mesh_edge_is_seam(
        sandbox3d_authoring_object_get_mesh(object),seam));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_authoring_mesh_edge_is_seam(
        sandbox3d_authoring_object_get_mesh(object),seam));
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_auto_uv_preview(void)
{
    henka_engine_config config={0};
    config.application_name="Henka automatic UV atlas regression";
    config.window_width=320;config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    sandbox3d_modeling_operator_session session={0};
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Auto UV source");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){32U,64U,32U,8U},2,2,2,&source)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine,scene,entity,source,8U,&object)==HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    henka_authoring_face_id face;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(source,0,&face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,face,false)==HENKA_SUCCESS);
    const henka_vec2 original=henka_authoring_mesh_get_face(source,face)->uvs[0];
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,object,SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_AUTO)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,0.01f,false,false)==HENKA_SUCCESS);
    const henka_authoring_mesh* visible=sandbox3d_authoring_object_get_display_mesh(object);
    const henka_authoring_mesh* committed=sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(visible!=committed);
    const henka_vec2 preview=henka_authoring_mesh_get_face(visible,face)->uvs[0];
    HENKA_TEST_ASSERT(preview.x>0 && preview.x<1 && preview.y>0 && preview.y<1);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(committed,face)->uvs[0].x==original.x);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_display_mesh(object)==
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,object,SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_AUTO)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,0.01f,false,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),face)->uvs[0].x==preview.x);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),face)->uvs[0].x==original.x);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),face)->uvs[0].x==preview.x);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session,object,SANDBOX3D_MODELING_OPERATOR_UV_ISLAND_TRANSFORM)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_uv_affine(&session,
        (henka_vec2){1,1},0,(henka_vec2){0.5f,0.5f},(henka_vec2){0.125f,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,0,false,false)==HENKA_SUCCESS);
    const henka_vec2 moved=henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_display_mesh(object),face)->uvs[0];
    HENKA_TEST_ASSERT(fabsf(moved.x-(preview.x+0.125f))<1e-6f && moved.y==preview.y);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),face)->uvs[0].x==preview.x);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),face)->uvs[0].x==moved.x);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),face)->uvs[0].x==preview.x);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),face)->uvs[0].x==moved.x);
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_rig_weight_authoring(void)
{
    henka_engine_config config={0};
    config.application_name="Henka rig weight authoring regression";
    config.window_width=320;config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Weighted box");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){64U,128U,64U,8U},2,2,2,&source)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine,scene,entity,source,8U,&object)==HENKA_SUCCESS);
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(object);
    henka_skeleton rig={0};
    henka_skeleton_bone bone={0};
    (void)snprintf(bone.name,sizeof(bone.name),"root");
    bone.parent=HENKA_SKELETON_NO_PARENT;bone.rest=henka_transform_identity();bone.length=1.0f;
    uint32_t index;
    HENKA_TEST_ASSERT(henka_skeleton_append(&rig,&bone,&index)==HENKA_SUCCESS);
    (void)snprintf(bone.name,sizeof(bone.name),"child");
    bone.parent=0U;bone.rest.position.y=1.0f;
    HENKA_TEST_ASSERT(henka_skeleton_append(&rig,&bone,&index)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(object,&rig)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bind_skin(object,2U)==HENKA_SUCCESS);
    henka_authoring_vertex_id selected;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(source,0U,&selected)==HENKA_SUCCESS);
    const henka_vec3 center=henka_authoring_mesh_get_vertex(source,selected)->position;
    const henka_skin_weights root_weight={1U,(const henka_skin_influence[]){{0U,1.0f}}};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_skin_weights(object,selected,&root_weight)==HENKA_SUCCESS);
    henka_skin_brush brush={center,0.1f,1.0f,1.0f,1U};
    size_t changed=0U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_paint_skin(object,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    henka_skin_weights weights;
    HENKA_TEST_ASSERT(henka_skin_binding_get_weights(sandbox3d_authoring_object_get_skin_binding(object),selected,&weights)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(weights.count==1U && weights.influences[0].bone==1U && weights.influences[0].weight==1.0f);
    /* Reset the vertex, then paint through a world ray hitting that same
     * corner. A distant miss must not publish any new weight record. */
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_skin_weights(object,selected,&root_weight)==HENKA_SUCCESS);
    const henka_ray hit={(henka_vec3){center.x,center.y,center.z*3.0f},(henka_vec3){0,0,center.z>0?-1.0f:1.0f}};
    /* Exact queued screen sample, not direct ray: a clipped owner must not
     * add a weight or a history record. A visible sample still edits normally. */
    sandbox3d_weight_stroke_sample sample={0};
    sample.camera=henka_camera_create_orthographic(4.0f,320.0f/240.0f,0.1f,0.5f);
    /* Aim a little inside the face, not precisely on its numerical corner. */
    const henka_vec3 interior={center.x*0.98f,center.y*0.98f,center.z};
    sample.camera.position=(henka_vec3){interior.x,interior.y,hit.origin.z};
    HENKA_TEST_ASSERT(henka_camera_look_at(&sample.camera,interior));
    sample.width=320;sample.height=240;sample.point=(henka_vec2){160,120};sample.brush=brush;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_begin_weight_edit(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_paint_skin_screen_sample(object,&sample,&changed)==HENKA_ERROR_UNKNOWN && changed==0U);
    sample.camera.near_plane=5.0f;sample.camera.far_plane=10.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_paint_skin_screen_sample(object,&sample,&changed)==HENKA_ERROR_UNKNOWN && changed==0U);
    HENKA_TEST_ASSERT(henka_skin_binding_get_weights(sandbox3d_authoring_object_get_skin_binding(object),selected,&weights)==HENKA_SUCCESS &&
        weights.count==1U && weights.influences[0].bone==0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_finish_weight_edit(object,false)==HENKA_SUCCESS);
    sample.camera.near_plane=0.1f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_paint_skin_screen_sample(object,&sample,&changed)==HENKA_SUCCESS && changed==1U);
    HENKA_TEST_ASSERT(henka_skin_binding_get_weights(sandbox3d_authoring_object_get_skin_binding(object),selected,&weights)==HENKA_SUCCESS);
    float child_weight=0.0f,total_weight=0.0f;
    for(size_t i=0;i<weights.count;++i){total_weight+=weights.influences[i].weight;if(weights.influences[i].bone==1U)child_weight=weights.influences[i].weight;}
    HENKA_TEST_ASSERT(child_weight>0.0f && child_weight<1.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(total_weight,1.0f,1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo_weights(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_skin_binding_get_weights(sandbox3d_authoring_object_get_skin_binding(object),selected,&weights)==HENKA_SUCCESS &&
        weights.count==1U && weights.influences[0].bone==0U);
    /* The independently supplied world ray remains unaffected. */
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_paint_skin_ray(object,hit,10.0f,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    const henka_ray miss={(henka_vec3){100,100,100},(henka_vec3){0,0,-1}};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_paint_skin_ray(object,miss,10.0f,&brush,&changed)==HENKA_ERROR_UNKNOWN && changed==0U);
    HENKA_TEST_ASSERT(henka_skin_binding_get_weights(sandbox3d_authoring_object_get_skin_binding(object),selected,&weights)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(weights.count==1U && weights.influences[0].bone==1U && weights.influences[0].weight==1.0f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo_weights(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_skin_binding_get_weights(sandbox3d_authoring_object_get_skin_binding(object),selected,&weights)==HENKA_SUCCESS &&
        weights.count==1U && weights.influences[0].bone==0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo_weights(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_begin_weight_edit(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_skin_weights(object,selected,&root_weight)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_unbind_skin(object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_finish_weight_edit(object,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_skin_binding_get_weights(sandbox3d_authoring_object_get_skin_binding(object),selected,&weights)==HENKA_SUCCESS &&
        weights.count==1U && weights.influences[0].bone==1U);
    henka_skeleton_pose pose={0};
    HENKA_TEST_ASSERT(henka_skeleton_rest_pose(&rig,&pose)==HENKA_SUCCESS);
    pose.local[1].position.y+=0.5f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(object,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),selected)->position.y,center.y+0.5f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_paint_skin(object,&brush,&changed)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),selected)->position.y,center.y,0.0001f);
    HENKA_TEST_ASSERT(henka_skin_binding_get_weights(sandbox3d_authoring_object_get_skin_binding(object),selected,&weights)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(weights.count==1U && weights.influences[0].bone==1U);
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_destroy(&rig);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_character_asset_import(void)
{
    char path[160], clip_a_path[160], clip_b_path[160];
    char* const paths[] = {path, clip_a_path, clip_b_path};
    const char* const stems[] = {"henka_sandbox3d_character_import",
        "henka_sandbox3d_character_import_a", "henka_sandbox3d_character_import_b"};
    const char* const extensions[] = {"hskn", "hcl", "hcl"};
    for (size_t i = 0U; i < sizeof(paths) / sizeof(paths[0]); ++i)
    {
        FILE* reserved = henka_test_reserve_authoring_fixture(
            stems[i], extensions[i], paths[i], sizeof(path));
        HENKA_TEST_ASSERT(reserved != NULL);
        HENKA_TEST_ASSERT(fclose(reserved) == 0);
    }
    henka_engine_config config={0};
    config.application_name="Henka character asset regression";
    config.window_width=320;config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* mesh=NULL;
    sandbox3d_authoring_object* original=NULL,*imported=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity first=henka_scene_create_entity_named(scene,"Character source");
    const henka_entity second=henka_scene_create_entity_named(scene,"Character instance");
    HENKA_TEST_ASSERT(first!=HENKA_INVALID_ENTITY && second!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){64U,128U,64U,8U},2,2,2,&mesh)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(engine,scene,first,mesh,8U,&original)==HENKA_SUCCESS);
    henka_skeleton rig={0};
    henka_skeleton_bone bone={0};
    (void)snprintf(bone.name,sizeof(bone.name),"root");
    bone.parent=HENKA_SKELETON_NO_PARENT;bone.rest=henka_transform_identity();bone.length=1.0f;
    uint32_t index;
    HENKA_TEST_ASSERT(henka_skeleton_append(&rig,&bone,&index)==HENKA_SUCCESS);
    for (uint32_t i=1U;i<257U;++i)
    {
        (void)snprintf(bone.name,sizeof(bone.name),"joint%u",(unsigned)i);
        bone.rest.position.x=100.0f+(float)i;
        HENKA_TEST_ASSERT(henka_skeleton_append(&rig,&bone,&index)==HENKA_SUCCESS && index==i);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(original,&rig)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bind_skin(original,1U)==HENKA_SUCCESS);
    henka_authoring_vertex_id id;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(mesh,0U,&id)==HENKA_SUCCESS);
    const henka_skin_influence high={256U,1.0f};
    const henka_skin_weights weights={1U,&high};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_skin_weights(original,id,&weights)==HENKA_SUCCESS);
    henka_skeleton_pose pose={0};
    HENKA_TEST_ASSERT(henka_skeleton_rest_pose(&rig,&pose)==HENKA_SUCCESS);
    pose.local[256U].position.y=3.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(original,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_binding(original,path)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_binding_file(
        engine,scene,second,path,8U,&imported)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_skin_binding_is_current(imported));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_rig(imported)->count==257U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_skin_binding(imported)!=
        sandbox3d_authoring_object_get_skin_binding(original));
    const float y=henka_authoring_mesh_get_vertex(mesh,id)->position.y;
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(imported),id)->position.y,y,0.0001f);
    pose.local[256U].position.y=1.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(imported,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(imported),id)->position.y,y+1.0f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(original),id)->position.y,y+3.0f,0.0001f);
    /* Record separate clip files on the high-index weighted bone and load
     * them into the independently imported binding. Playback must not bake
     * deformation into the rest mesh or mutate the source character. */
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_clip(original, 1000U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_record_clip_key(
        original, 256U, 0U, HENKA_SKELETAL_STEP) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_clip(original, clip_a_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(original, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_clip(original, 1000U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(original, &pose) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_record_clip_key(
        original, 256U, 0U, HENKA_SKELETAL_STEP) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_clip(original, clip_b_path) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(imported) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_clip(imported, clip_a_path) == HENKA_SUCCESS);
    const henka_skeletal_clip* loaded_a = sandbox3d_authoring_object_get_clip(imported);
    HENKA_TEST_ASSERT(loaded_a != NULL && loaded_a != sandbox3d_authoring_object_get_clip_at(original, 0U));
    HENKA_TEST_ASSERT(henka_skeletal_clip_get_key_count(loaded_a) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_clip(imported, clip_b_path) == HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip(imported) == loaded_a);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(imported, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_clip(imported, clip_b_path) == HENKA_SUCCESS);
    const henka_skeletal_clip* loaded_b = sandbox3d_authoring_object_get_clip(imported);
    HENKA_TEST_ASSERT(loaded_b != NULL && loaded_b != sandbox3d_authoring_object_get_clip_at(original, 1U));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(imported, 0U) == HENKA_SUCCESS);

    const uint64_t imported_revision = sandbox3d_authoring_object_get_geometry_revision(imported);
    henka_mesh* rest_render = NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, second, &rest_render) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_start_animation(
        imported, 0U, HENKA_SKELETAL_LOOP, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(imported), id)->position.y, y + 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_crossfade_clip(
        imported, 1U, HENKA_SKELETAL_LOOP, 0U, 100U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(imported, 0.05) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(imported), id)->position.y, y + 2.0f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(imported, 0.05) == HENKA_SUCCESS);
    henka_skeletal_player player;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(imported, &player) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active == loaded_b && !player.incoming);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(imported), id)->position.y, y + 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(imported), id)->position.y, y, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(imported) == imported_revision);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_skin_binding_is_current(imported));

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(imported) == HENKA_SUCCESS);
    henka_mesh* restored_render = NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, second, &restored_render) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(restored_render == rest_render);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(original), id)->position.y, y + 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(original) == HENKA_SUCCESS);
    sandbox3d_authoring_object_destroy(imported);
    sandbox3d_authoring_object_destroy(original);
    henka_authoring_mesh_destroy(mesh);
    henka_scene_destroy(scene);
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_destroy(&rig);
    henka_engine_destroy(engine);
    for (size_t i = 0U; i < sizeof(paths) / sizeof(paths[0]); ++i)
    {
        HENKA_TEST_ASSERT(remove(paths[i]) == 0);
    }
}

static void henka_test_sandbox3d_owned_clip_timeline(void)
{
    henka_engine_config config={0};
    config.application_name="Henka owned clip timeline regression";
    config.window_width=320;config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    sandbox3d_authoring_object* object=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Timeline box");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    const henka_authoring_mesh_desc desc={64U,128U,64U,8U};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(engine,scene,entity,2,2,2,&desc,8U,&object)==HENKA_SUCCESS);
    henka_skeleton rig={0};
    henka_skeleton_bone bone={0};
    (void)snprintf(bone.name,sizeof(bone.name),"root");
    bone.parent=HENKA_SKELETON_NO_PARENT;bone.rest=henka_transform_identity();bone.length=1.0f;
    uint32_t index;
    HENKA_TEST_ASSERT(henka_skeleton_append(&rig,&bone,&index)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(object,&rig)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_clip(object,1000U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_clip(object,2000U)==HENKA_ERROR_INVALID_STATE);
    henka_skeleton changed_rig={0};
    HENKA_TEST_ASSERT(henka_skeleton_clone(&rig,&changed_rig)==HENKA_SUCCESS);
    changed_rig.bones[0].length=2.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(object,&changed_rig)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_record_clip_key(object,0U,0U,HENKA_SKELETAL_LINEAR)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bind_skin(object,1U)==HENKA_SUCCESS);
    henka_skeleton_pose pose={0};
    HENKA_TEST_ASSERT(henka_skeleton_rest_pose(&rig,&pose)==HENKA_SUCCESS);
    pose.local[0].position.y=2.0f;
    const char* preview_project="build/test_tmp/active_skin_project.henka";
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_project(object,preview_project,
        "build/test_tmp/active_skin_project.hams")==HENKA_SUCCESS);
    char preview_source[512];
    (void)snprintf(preview_source,sizeof(preview_source),"%s",
        sandbox3d_authoring_object_get_source_path(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(object,&pose)==HENKA_SUCCESS);
    const size_t preview_allocations=henka_memory_get_allocation_count();
    const uint64_t preview_revision=sandbox3d_authoring_object_get_geometry_revision(object);
    const henka_authoring_mesh* preview_mesh=sandbox3d_authoring_object_get_display_mesh(object);
    for (size_t attempt=0U;attempt<3U;++attempt)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(object,preview_project)==HENKA_ERROR_INVALID_STATE);
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==preview_allocations);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==preview_revision);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_display_mesh(object)==preview_mesh);
    }
    HENKA_TEST_ASSERT(remove(preview_project)==0);
    HENKA_TEST_ASSERT(remove(preview_source)==0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_record_clip_key(object,0U,1000U,HENKA_SKELETAL_LINEAR)==HENKA_SUCCESS);
    const henka_skeletal_clip* clip=sandbox3d_authoring_object_get_clip(object);
    HENKA_TEST_ASSERT(henka_skeletal_clip_get_key_count(clip)==2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_clip_key(object,0U,1000U,0U)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_clip_duration(object,999U)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_start_animation(object,0U,HENKA_SKELETAL_CLAMP,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_animation_playing(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_record_clip_key(object,0U,1U,HENKA_SKELETAL_STEP)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_discard_clip(object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(object,&pose)==HENKA_ERROR_INVALID_STATE);
    henka_skeletal_player player;
    for (size_t i=0U;i<3U;++i)
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,0.00025)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active_phase==0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,0.00025)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active_phase==1U);
    const henka_transform* first_storage=sandbox3d_authoring_object_borrow_skin_preview_pose(object)->local;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,0.001)==HENKA_SUCCESS);
    const henka_transform* second_storage=sandbox3d_authoring_object_borrow_skin_preview_pose(object)->local;
    HENKA_TEST_ASSERT(first_storage!=second_storage);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,0.001)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_borrow_skin_preview_pose(object)->local==first_storage);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,0.497)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active_phase==500U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_skin_preview_pose(object,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(pose.local[0].position.y,1.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_pause_animation(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,1.0)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active_phase==500U && !player.playing);
    /* A joint drag over a paused clip may be cancelled. The visible pose
     * and timeline cursor must both return to the pre-drag state. */
    henka_skeleton_pose moved_pose={0};
    HENKA_TEST_ASSERT(henka_skeleton_pose_clone(&pose,&moved_pose)==HENKA_SUCCESS);
    moved_pose.local[0].position.y+=0.25f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_joint_drag(object,&moved_pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_resume_animation(object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_discard_clip(object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_finish_joint_drag(object,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(sandbox3d_authoring_object_borrow_skin_preview_pose(object)->local[0].position.y,1.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active==clip && player.active_phase==500U && !player.playing);
    henka_memory_test_fail_after(0U);
    const henka_result failed_joint=sandbox3d_authoring_object_preview_joint_drag(object,&moved_pose);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed_joint==HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active==clip && player.active_phase==500U && !player.playing);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_joint_drag(object,&moved_pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_finish_joint_drag(object,NULL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(sandbox3d_authoring_object_borrow_skin_preview_pose(object)->local[0].position.y,1.25f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_start_animation(object,500U,HENKA_SKELETAL_CLAMP,false)==HENKA_SUCCESS);
    henka_skeleton_pose_destroy(&moved_pose);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_resume_animation(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,1.0e30)==HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active_phase==500U && player.playing);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,120.0)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active_phase==1000U && !player.playing);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_start_animation(object,500U,HENKA_SKELETAL_CLAMP,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_record_clip_key(object,0U,500U,HENKA_SKELETAL_STEP)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_skeletal_clip_get_key_count(clip)==3U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_start_animation(object,750U,HENKA_SKELETAL_CLAMP,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_skin_preview_pose(object,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(pose.local[0].position.y,1.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_animation_playing(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_remove_clip_key(object,0U,500U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_clip_key(object,0U,1000U,750U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_clip_duration(object,750U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(object,1U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_get_clip(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip_at(object,0U)==clip);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_clip(object,1000U)==HENKA_SUCCESS);
    pose.local[0].position.y=4.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(object,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_record_clip_key(object,0U,0U,HENKA_SKELETAL_STEP)==HENKA_SUCCESS);
    const henka_skeletal_clip* second=sandbox3d_authoring_object_get_clip(object);
    const size_t initial_slots = sandbox3d_authoring_object_get_clip_slot_count(object);
    HENKA_TEST_ASSERT(initial_slots >= 2U);
    for (size_t i = 0U; i < 25U; ++i)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_append_clip_slot(object)==HENKA_SUCCESS);
    }
    const size_t expanded_slot = initial_slots + 24U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip_slot_count(object)==initial_slots+25U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip_at(object,0U)==clip);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip_at(object,1U)==second);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(object,expanded_slot)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_clip(object,2000U)==HENKA_SUCCESS);
    const henka_skeletal_clip* expanded = sandbox3d_authoring_object_get_clip(object);
    HENKA_TEST_ASSERT(expanded && henka_skeletal_clip_get_duration(expanded)==2000U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(object,0U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_start_animation(object,0U,HENKA_SKELETAL_CLAMP,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_crossfade_clip(object,1U,HENKA_SKELETAL_LOOP,0U,100U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,0.05)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_pause_animation(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.incoming==second && player.fade_elapsed==50U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_discard_clip(object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(object,2U)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_append_clip_slot(object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip_slot_count(object)==initial_slots+25U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_resume_animation(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,0.05)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip_slot(object)==1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active==second && !player.incoming);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_skin_preview_pose(object,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(pose.local[0].position.y,4.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_crossfade_clip(object,expanded_slot,HENKA_SKELETAL_CLAMP,0U,100U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_tick_animation(object,0.1)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip_slot(object)==expanded_slot);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS && player.active==expanded);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_discard_clip(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(object,1U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_discard_clip(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(object,0U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_discard_clip(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_get_clip(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_unbind_skin(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(object,&changed_rig)==HENKA_SUCCESS);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_destroy(&changed_rig);
    henka_skeleton_destroy(&rig);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_clip_playback(void)
{
    henka_engine_config config={0};
    config.application_name="Henka clip playback regression";
    config.window_width=320;config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    sandbox3d_authoring_object* object=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Animated box");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    const henka_authoring_mesh_desc desc={64U,128U,64U,8U};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(engine,scene,entity,2,2,2,&desc,8U,&object)==HENKA_SUCCESS);
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(object);
    henka_skeleton rig={0};
    henka_skeleton_bone bone={0};
    (void)snprintf(bone.name,sizeof(bone.name),"root");
    bone.parent=HENKA_SKELETON_NO_PARENT;bone.rest=henka_transform_identity();bone.length=1.0f;
    uint32_t index;
    HENKA_TEST_ASSERT(henka_skeleton_append(&rig,&bone,&index)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(object,&rig)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bind_skin(object,1U)==HENKA_SUCCESS);
    henka_skeletal_clip* clip=NULL,*wrong=NULL;
    HENKA_TEST_ASSERT(henka_skeletal_clip_create(&rig,1000U,&clip)==HENKA_SUCCESS);
    henka_skeletal_key key={0};
    key.local=henka_transform_identity();key.interpolation=HENKA_SKELETAL_LINEAR;
    HENKA_TEST_ASSERT(henka_skeletal_clip_set_key(clip,&key)==HENKA_SUCCESS);
    key.tick=1000U;key.local.position.y=2.0f;
    HENKA_TEST_ASSERT(henka_skeletal_clip_set_key(clip,&key)==HENKA_SUCCESS);
    rig.bones[0].length=2.0f;
    HENKA_TEST_ASSERT(henka_skeletal_clip_create(&rig,1000U,&wrong)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_clip(object,wrong,500U,HENKA_SKELETAL_CLAMP)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    henka_authoring_vertex_id vertex;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(sandbox3d_authoring_object_get_mesh(object),0U,&vertex)==HENKA_SUCCESS);
    const henka_vec3 original=henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),vertex)->position;
    henka_skeletal_player player={0};
    henka_skeleton_pose pose={0};
    HENKA_TEST_ASSERT(henka_skeletal_player_start(&player,clip,HENKA_SKELETAL_CLAMP,0U,true,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_player(object,&player)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_advance_player(object,&player,500U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active_phase==500U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.y,original.y+1.0f,0.0001f);
    const henka_authoring_mesh* visible=sandbox3d_authoring_object_get_display_mesh(object);
    const henka_transform* visible_storage=sandbox3d_authoring_object_borrow_skin_preview_pose(object)->local;
    const uint64_t render_revision=scene->render_revision,content_revision=scene->content_revision;
    scene->render_revision=UINT64_MAX-1U;
    scene->content_revision=UINT64_MAX-1U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_advance_player(object,&player,250U)==HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_borrow_skin_preview_pose(object)->local==visible_storage);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(visible_storage[0].position.y,1.0f,0.0001f);
    HENKA_TEST_ASSERT(player.active_phase==500U && player.playing);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_display_mesh(object)==visible);
    scene->render_revision=render_revision;scene->content_revision=content_revision;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_advance_player(object,&player,500U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(player.active_phase==1000U && !player.playing);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.y,original.y+2.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),vertex)->position.y,original.y,0.0001f);
    henka_skeletal_clip_destroy(wrong);henka_skeletal_clip_destroy(clip);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_destroy(&rig);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_weight_stroke_samples(void)
{
    sandbox3d_weight_stroke_queue queue={0};
    sandbox3d_weight_stroke_sample sample;
    henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,0.1f,1000.0f);
    henka_skin_brush brush={{0,0,0},1.0f,0.5f,1.0f,0U};
    const henka_vec2 start={10.0f,20.0f};
    bool added=false;
    HENKA_TEST_ASSERT(sandbox3d_weight_stroke_enqueue(&queue,(henka_vec2){0,0},start,true,
        &camera,800,600,&brush,4.0f,&added)==HENKA_SUCCESS && added);
    HENKA_TEST_ASSERT(sandbox3d_weight_stroke_peek(&queue,&sample));
    HENKA_TEST_ASSERT(sample.point.x==start.x && sample.point.y==start.y);
    sandbox3d_weight_stroke_consume(&queue);
    HENKA_TEST_ASSERT(!sandbox3d_weight_stroke_peek(&queue,&sample));
    HENKA_TEST_ASSERT(sandbox3d_weight_stroke_enqueue(&queue,start,(henka_vec2){12,21},false,
        &camera,800,600,&brush,4.0f,&added)==HENKA_SUCCESS && !added);
    HENKA_TEST_ASSERT(sandbox3d_weight_stroke_enqueue(&queue,start,(henka_vec2){22,20},false,
        &camera,800,600,&brush,4.0f,&added)==HENKA_SUCCESS && added);
    for (size_t i=1U;i<=3U;++i)
    {
        HENKA_TEST_ASSERT(sandbox3d_weight_stroke_peek(&queue,&sample));
        HENKA_TEST_ASSERT(sample.point.x==10.0f+4.0f*(float)i && sample.point.y==20.0f);
        sandbox3d_weight_stroke_consume(&queue);
    }
    HENKA_TEST_ASSERT(!sandbox3d_weight_stroke_peek(&queue,&sample));

    HENKA_TEST_ASSERT(sandbox3d_weight_stroke_enqueue(&queue,(henka_vec2){0,0},
        (henka_vec2){300,400},false,&camera,800,600,&brush,4.0f,&added)==HENKA_SUCCESS && added);
    henka_vec2 previous={0};
    size_t count=0U;
    while (sandbox3d_weight_stroke_peek(&queue,&sample))
    {
        const float dx=sample.point.x-previous.x,dy=sample.point.y-previous.y;
        HENKA_TEST_ASSERT(dx>0.0f && dy>0.0f && sqrtf(dx*dx+dy*dy)<=4.0001f);
        previous=sample.point;
        sandbox3d_weight_stroke_consume(&queue);
        ++count;
    }
    HENKA_TEST_ASSERT(count==125U && previous.x==300.0f && previous.y==400.0f);

    /* A finer authored spacing is independent of the scheduling budget. */
    HENKA_TEST_ASSERT(sandbox3d_weight_stroke_enqueue(&queue,(henka_vec2){2,0},
        (henka_vec2){0,0},false,&camera,800,600,&brush,0.25f,&added)==HENKA_SUCCESS && added);
    for (size_t i=1U;i<=8U;++i)
    {
        HENKA_TEST_ASSERT(sandbox3d_weight_stroke_peek(&queue,&sample));
        HENKA_TEST_ASSERT(sample.point.x==2.0f-0.25f*(float)i);
        sandbox3d_weight_stroke_consume(&queue);
    }
    HENKA_TEST_ASSERT(!queue.count);

    /* Preserve FIFO ownership and captured camera/brush state across wrap,
     * growth and allocator failure; no input samples may be discarded. */
    for (size_t i=0U;i<8U;++i)
    {
        camera.position.x=(float)i;
        brush.bone=(uint32_t)i;
        HENKA_TEST_ASSERT(sandbox3d_weight_stroke_enqueue(&queue,start,(henka_vec2){(float)i,20},
            true,&camera,800,600,&brush,4.0f,&added)==HENKA_SUCCESS && added);
    }
    henka_memory_test_fail_after(0U);
    const henka_result failed=sandbox3d_weight_stroke_enqueue(&queue,start,(henka_vec2){8,20},
        true,&camera,800,600,&brush,4.0f,&added);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed==HENKA_ERROR_OUT_OF_MEMORY && queue.count==8U);
    for (size_t i=0U;i<5U;++i)
    {
        HENKA_TEST_ASSERT(sandbox3d_weight_stroke_peek(&queue,&sample));
        HENKA_TEST_ASSERT(sample.point.x==(float)i && sample.camera.position.x==(float)i && sample.brush.bone==i);
        sandbox3d_weight_stroke_consume(&queue);
    }
    for (size_t i=8U;i<33U;++i)
    {
        camera.position.x=(float)i;brush.bone=(uint32_t)i;
        HENKA_TEST_ASSERT(sandbox3d_weight_stroke_enqueue(&queue,start,(henka_vec2){(float)i,20},
            true,&camera,800,600,&brush,4.0f,&added)==HENKA_SUCCESS && added);
    }
    for (size_t i=5U;i<33U;++i)
    {
        HENKA_TEST_ASSERT(sandbox3d_weight_stroke_peek(&queue,&sample));
        HENKA_TEST_ASSERT(sample.point.x==(float)i && sample.camera.position.x==(float)i &&
            sample.brush.bone==i && sample.width==800 && sample.height==600);
        sandbox3d_weight_stroke_consume(&queue);
    }
    HENKA_TEST_ASSERT(!queue.count);
    added=true;
    HENKA_TEST_ASSERT(sandbox3d_weight_stroke_enqueue(&queue,start,(henka_vec2){NAN,0},false,
        &camera,800,600,&brush,4.0f,&added)==HENKA_ERROR_INVALID_ARGUMENT && added && !queue.count);
    HENKA_TEST_ASSERT(sandbox3d_weight_stroke_enqueue(&queue,(henka_vec2){-FLT_MAX,0},
        (henka_vec2){FLT_MAX,0},false,&camera,800,600,&brush,4.0f,&added)==HENKA_ERROR_LIMIT && !queue.count);
    sandbox3d_weight_stroke_clear(&queue);
    HENKA_TEST_ASSERT(!queue.segments && !queue.count && !queue.capacity);
}

static void henka_test_sandbox3d_skin_preview(void)
{
    henka_engine_config config={0};
    config.application_name="Henka skin preview regression";
    config.window_width=320;config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Rigged source");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){64U,128U,64U,8U},2,2,2,&source)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine,scene,entity,source,8U,&object)==HENKA_SUCCESS);
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(object);
    henka_skeleton skeleton={0};
    henka_skeleton_bone root={0};
    (void)snprintf(root.name,sizeof(root.name),"root");
    root.parent=HENKA_SKELETON_NO_PARENT;root.rest=henka_transform_identity();root.length=2.0f;
    uint32_t index;
    HENKA_TEST_ASSERT(henka_skeleton_append(&skeleton,&root,&index)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(object,&skeleton)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bind_skin(object,4U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_skin_binding_is_current(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(object,&skeleton)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bind_skin(object,4U)==HENKA_ERROR_INVALID_STATE);
    henka_skeleton_pose pose={0};
    HENKA_TEST_ASSERT(henka_skeleton_rest_pose(&skeleton,&pose)==HENKA_SUCCESS);
    henka_authoring_vertex_id vertex;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(source,0U,&vertex)==HENKA_SUCCESS);
    const henka_vec3 original=henka_authoring_mesh_get_vertex(source,vertex)->position;
    henka_mesh* original_render=NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&original_render)==HENKA_SUCCESS);
    pose.local[0].position.y=2.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(object,&pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_skin_preview(object));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.y,original.y+2.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_unbind_skin(object)==HENKA_ERROR_INVALID_STATE);
    const henka_authoring_mesh* visible=sandbox3d_authoring_object_get_display_mesh(object);
    henka_skeleton_pose invalid={0};
    HENKA_TEST_ASSERT(henka_skeleton_pose_clone(&pose,&invalid)==HENKA_SUCCESS);
    invalid.local[0].rotation=(henka_quat){0};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(object,&invalid)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_display_mesh(object)==visible);
    henka_authoring_mesh* unrelated=NULL;
    HENKA_TEST_ASSERT(henka_authoring_mesh_clone(source,&unrelated)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_candidate(object,unrelated)==HENKA_ERROR_INVALID_STATE);
    pose.local[0].position.y=3.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(object,&pose)==HENKA_SUCCESS);
    henka_skeleton_pose visible_pose={0};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_skin_preview_pose(object,&visible_pose)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(visible_pose.local[0].position.y==3.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.y,original.y+3.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    henka_mesh* restored_render=NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&restored_render)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(restored_render==original_render);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_skin_preview_pose(object,&visible_pose)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_candidate(object,unrelated)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(object,&pose)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_skin_binding_is_current(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_skin_binding(object)!=NULL);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(object,&pose)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_unbind_skin(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bind_skin(object,4U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_skin_binding_is_current(object));
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_pose_destroy(&invalid);
    henka_skeleton_pose_destroy(&visible_pose);
    henka_skeleton_destroy(&skeleton);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_simplify_modifier_preview(void)
{
    henka_engine_config config={0};config.application_name="Henka simplify preview regression";
    config.window_width=320;config.window_height=240;
    henka_engine* engine=NULL;henka_scene* scene=NULL;henka_authoring_mesh* source=NULL;sandbox3d_authoring_object* object=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Simplify source");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_uv_sphere(&(henka_authoring_mesh_desc){512,1800,1200,4},1,24,12,&source)==HENKA_SUCCESS);
    const size_t original_faces=henka_authoring_mesh_get_counts(source).faces;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(engine,scene,entity,source,8,&object)==HENKA_SUCCESS);
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(object);
    henka_mesh* original=NULL;HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&original)==HENKA_SUCCESS && original && original->index_count==528*3);
    henka_authoring_modifier stack[2]={{.type=HENKA_AUTHORING_MODIFIER_TRIANGULATE,.enabled=true},
        {.type=HENKA_AUTHORING_MODIFIER_SIMPLIFY,.enabled=true,.copies=396,.offset={.45f,.15f,.85f}}};
    henka_authoring_modifier_report report={0};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_modifiers(object,stack,2,&report)==HENKA_SUCCESS && report.evaluated.faces==396);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision && henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==original_faces);
    henka_mesh* reduced=NULL;HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&reduced)==HENKA_SUCCESS && reduced && reduced!=original && reduced->index_count==396*3);
    const henka_authoring_mesh* visible=sandbox3d_authoring_object_get_display_mesh(object);
    stack[1].offset.x=0;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_refresh_modifier_preview(object,stack,2,NULL)==HENKA_ERROR_LIMIT && sandbox3d_authoring_object_get_display_mesh(object)==visible);
    henka_mesh* current=NULL;HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&current)==HENKA_SUCCESS && current==reduced);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS && sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&current)==HENKA_SUCCESS && current==original);
    stack[1].offset.x=.45f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_modifiers(object,stack,2,NULL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS && henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==396);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS && henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==original_faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS && henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==396);
    sandbox3d_authoring_object_destroy(object);henka_authoring_mesh_destroy(source);henka_scene_destroy(scene);henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modifier_stack_preview(void)
{
    henka_engine_config config={0};
    config.application_name="Henka modifier preview regression";
    config.window_width=320;config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Modifier source");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){64U,128U,64U,8U},2,2,2,&source)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine,scene,entity,source,8U,&object)==HENKA_SUCCESS);
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(object);
    henka_authoring_modifier refine[3]={0};
    refine[0].type=HENKA_AUTHORING_MODIFIER_TRIANGULATE;
    refine[1].type=HENKA_AUTHORING_MODIFIER_LOOP;
    refine[2].type=HENKA_AUTHORING_MODIFIER_RELAX;
    refine[2].amount=0.25f;
    for (size_t i=0;i<3;++i) refine[i].enabled=true;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_modifiers(object,refine,3,NULL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_display_mesh(object)).faces==48U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==6U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_refresh_modifier_preview(object,refine+1,2,NULL)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_display_mesh(object)).faces==48U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    henka_authoring_modifier stack[2]={0};
    stack[0].type=HENKA_AUTHORING_MODIFIER_ARRAY;
    stack[0].enabled=true;stack[0].copies=3;stack[0].offset.x=3;
    stack[1].type=HENKA_AUTHORING_MODIFIER_SHEAR;
    stack[1].axis=HENKA_AUTHORING_MODIFIER_X;stack[1].enabled=true;stack[1].amount=0.25f;
    henka_authoring_modifier_report report;
    henka_authoring_modifier_recipe stored={0};
    stored.count=1U;stored.items[0]=stack[1];
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_modifier_recipe(object,&stored)==HENKA_SUCCESS);
    henka_mesh* original_render=NULL;
    henka_bounds original_bounds;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&original_render)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene,entity,&original_bounds)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_modifiers(object,stack,2,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(report.applied==2 && report.evaluated.faces==18);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_modifier_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==6);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_modifiers(object,stack,2,NULL)==HENKA_ERROR_INVALID_STATE);
    const henka_authoring_mesh* visible=sandbox3d_authoring_object_get_display_mesh(object);
    henka_mesh* visible_render=NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&visible_render)==HENKA_SUCCESS);
    henka_authoring_vertex_id first,copy;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(visible,0U,&first)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(visible,8U,&copy)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(visible,copy)->position.y-
        henka_authoring_mesh_get_vertex(visible,first)->position.y,0.75f,0.0001f);
    henka_authoring_modifier invalid=stack[0];
    invalid.copies=0U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_refresh_modifier_preview(object,&invalid,1U,&report)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_display_mesh(object)==visible);
    henka_mesh* current_render=NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&current_render)==HENKA_SUCCESS &&
        current_render==visible_render);
    henka_authoring_modifier_recipe evaluated;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_preview_modifier_recipe(object,&evaluated)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(evaluated.count==2U && evaluated.items[0].copies==3U);
    const uint64_t render_revision=scene->render_revision,content_revision=scene->content_revision;
    scene->render_revision=UINT64_MAX-1U;
    scene->content_revision=UINT64_MAX-1U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_refresh_modifier_preview(object,stack,1U,NULL)==HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_display_mesh(object)==visible);
    scene->render_revision=render_revision;scene->content_revision=content_revision;
    const henka_authoring_modifier reversed[2]={stack[1],stack[0]};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_refresh_modifier_preview(object,reversed,2U,&report)==HENKA_SUCCESS);
    visible=sandbox3d_authoring_object_get_display_mesh(object);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(visible,0U,&first)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(visible,8U,&copy)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(visible,copy)->position.y-
        henka_authoring_mesh_get_vertex(visible,first)->position.y,0.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_preview_modifier_recipe(object,&evaluated)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(evaluated.items[0].type==HENKA_AUTHORING_MODIFIER_SHEAR);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_refresh_modifier_preview(object,NULL,0U,&report)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(report.applied==0U && report.evaluated.faces==6U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_modifier_recipe(object,&evaluated)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(evaluated.count==1U && evaluated.items[0].type==HENKA_AUTHORING_MODIFIER_SHEAR);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_modifier_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_preview_modifier_recipe(object,&evaluated)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&current_render)==HENKA_SUCCESS &&
        current_render==original_render);
    henka_bounds restored_bounds;
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene,entity,&restored_bounds)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(restored_bounds.center.x,original_bounds.center.x,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(restored_bounds.extents.x,original_bounds.extents.x,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    henka_authoring_mesh* unrelated=NULL;
    HENKA_TEST_ASSERT(henka_authoring_mesh_clone(sandbox3d_authoring_object_get_mesh(object),&unrelated)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_candidate(object,unrelated)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_refresh_modifier_preview(object,stack,2U,NULL)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_display_mesh(object)==unrelated);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_modifiers(object,stack,2,NULL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_modifier_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==18);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==6);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==18);
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_face_region_preview(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Face Region Modeling Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Face Region Modeling Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &(henka_authoring_mesh_desc){32U, 64U, 32U, 8U},
        2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 3U, true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 6U &&
        after.edges == before.edges + 12U && after.faces == before.faces + 6U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    for (index = 0U; index < after.edges; ++index)
    {
        henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_edge* edge;
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge_id_at(
            sandbox3d_authoring_object_get_mesh(object), index, &edge_id) == HENKA_SUCCESS);
        edge = henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), edge_id);
        HENKA_TEST_ASSERT(edge != NULL && edge->face_count <= 2U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_uv_face_workflow(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec2 before_uv;
    henka_vec2 projected_uv;
    henka_vec2 packed_uv;
    henka_vec2 transformed_uv;
    henka_vec2 restored_uv;
    henka_vec2 undone_uv;
    henka_entity entity;

    config.application_name = "Henka UV Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "UV Operator Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &(henka_authoring_mesh_desc){32U, 64U, 32U, 8U}, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        source, face_id, 0U, &before_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_PROJECT) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), face_id, 0U, &packed_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(packed_uv.x == before_uv.x && packed_uv.y == before_uv.y);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), face_id, 0U, &packed_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(packed_uv.x == before_uv.x && packed_uv.y == before_uv.y);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_PROJECT) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), face_id, 0U, &projected_uv) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_PACK) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.02f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), face_id, 0U, &packed_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(packed_uv.x >= 0.019f && packed_uv.y >= 0.019f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), face_id, 0U, &undone_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(undone_uv.x == projected_uv.x && undone_uv.y == projected_uv.y);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_TRANSFORM) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), face_id, 0U, &restored_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(restored_uv.x == packed_uv.x && restored_uv.y == packed_uv.y);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_TRANSFORM) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), face_id, 0U, &transformed_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(transformed_uv.x != packed_uv.x || transformed_uv.y != packed_uv.y);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), face_id, 0U, &restored_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(restored_uv.x == packed_uv.x && restored_uv.y == packed_uv.y);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_uv_island_workflow(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[6];
    henka_vec2 before_second_uv;
    henka_vec2 transformed_second_uv;
    henka_entity entity;

    config.application_name = "Henka UV Island Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "UV Island Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){32U, 64U, 32U, 8U}, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 1U, vertices, 6U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        source, 2U, 1U, &before_second_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_ISLAND_TRANSFORM) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), 2U, 1U, &transformed_second_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(transformed_second_uv.x == before_second_uv.x &&
        transformed_second_uv.y == before_second_uv.y);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
        sandbox3d_authoring_object_get_mesh(object), 2U, 1U, &transformed_second_uv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(transformed_second_uv.x > before_second_uv.x);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_ISLAND_PACK) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.02f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_face_uvs_are_finite(
        sandbox3d_authoring_object_get_mesh(object), 1U));
    HENKA_TEST_ASSERT(henka_authoring_mesh_face_uvs_are_finite(
        sandbox3d_authoring_object_get_mesh(object), 2U));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_uv_global_workflow(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_mesh* mesh;
    henka_authoring_mesh_desc actual_desc;
    henka_authoring_face_id face_id;
    henka_entity entity;
    size_t face_slot;

    config.application_name = "Henka Global UV Pack Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Global UV Pack Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 8U},
        2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_PACK_ALL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_PACK_ALL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.02f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    mesh = sandbox3d_authoring_object_get_mesh(object);
    actual_desc = henka_authoring_mesh_get_desc(mesh);
    for (face_slot = 0U; face_slot < actual_desc.max_faces; ++face_slot)
    {
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) == HENKA_SUCCESS)
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_face_uvs_are_finite(mesh, face_id));
        }
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(mesh));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_PLANAR) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.02f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_uv_cylindrical_workflow(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_mesh* mesh;
    const henka_vec3 positions[8] = {
        {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f},
        {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f},
        {1.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 1.0f},
        {-1.0f, 2.0f, 0.0f}, {0.0f, 2.0f, -1.0f}};
    const henka_authoring_vertex_id faces[4][4] = {
        {1U, 2U, 6U, 5U}, {2U, 3U, 7U, 6U},
        {3U, 4U, 8U, 7U}, {4U, 1U, 5U, 8U}};
    henka_authoring_face_id face_ids[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Cylindrical UV Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Cylindrical UV Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){32U, 64U, 32U, 8U}, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){4.0f, -2.0f}, 0U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 4U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, faces[index], 4U, 0U, true, &face_ids[index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_ids[0], false) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object,
        SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_CYLINDRICAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.02f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object,
        SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_CYLINDRICAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.02f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    mesh = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(mesh));
    for (index = 0U; index < 4U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_face_uvs_are_finite(mesh, face_ids[index]));
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_edge_is_seam(
        mesh, henka_authoring_mesh_get_face(mesh, face_ids[2])->edges[0U]));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_uv_spherical_workflow(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_mesh* mesh;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_entity entity;
    size_t edge_slot;
    size_t face_slot;
    size_t seam_count = 0U;

    config.application_name = "Henka Spherical UV Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Spherical UV Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_uv_sphere(
        &(henka_authoring_mesh_desc){64U, 128U, 128U, 16U}, 1.0f, 8U, 4U,
        &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 16U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object,
        SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_SPHERICAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.02f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object,
        SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_SPHERICAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.02f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    mesh = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(mesh));
    for (face_slot = 0U; face_slot < 128U; ++face_slot)
    {
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) ==
                HENKA_SUCCESS &&
            face_id != HENKA_AUTHORING_INVALID_ID)
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_face_uvs_are_finite(mesh, face_id));
        }
    }
    for (edge_slot = 0U; edge_slot < 128U; ++edge_slot)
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
    HENKA_TEST_ASSERT(seam_count > 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_loose_renderer_bridge(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge = HENKA_AUTHORING_INVALID_ID;
    henka_entity edge_entity;
    henka_entity point_entity;
    henka_mesh* render_mesh = NULL;
    henka_bounds bounds;

    config.application_name = "Henka Sandbox Loose Renderer Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);

    edge_entity = henka_scene_create_entity_named(scene, "Wire Source");
    HENKA_TEST_ASSERT(edge_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){8U, 8U, 4U, 4U}, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){-1.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U,
        &first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U,
        &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, first, second, false, &edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, edge_entity, source, 8U, &object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, edge_entity, &render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_mesh != NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene, edge_entity, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.x, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.extents.x, 1.5f, 0.0001f);
    sandbox3d_authoring_object_destroy(object);
    object = NULL;
    henka_authoring_mesh_destroy(source);
    source = NULL;

    point_entity = henka_scene_create_entity_named(scene, "Point Source");
    HENKA_TEST_ASSERT(point_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){4U, 4U, 1U, 3U}, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){3.0f, 4.0f, 5.0f}, (henka_vec2){0.0f, 0.0f}, 0U,
        &first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, point_entity, source, 8U, &object) == HENKA_SUCCESS);
    render_mesh = NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, point_entity, &render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_mesh != NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene, point_entity, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.x, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.y, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.z, 5.0f, 0.0001f);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_loose_component_creation(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id added = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Loose Component Creation Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Loose Component Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){8U, 8U, 1U, 3U}, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U,
        &first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U,
        &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);

    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_add_loose_vertex(
        object, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){0.5f, 0.0f}, 3U,
        &added) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(added != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U &&
        after.edges == before.edges && after.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices + 1U);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_add_loose_edge(
        object, first, second, false, &edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(edge != HENKA_AUTHORING_INVALID_ID);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices && after.edges == 1U &&
        after.faces == 0U);

    before = after;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_add_loose_vertex(
        object, (henka_vec3){3.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U,
        &added) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(added != HENKA_AUTHORING_INVALID_ID &&
        after.vertices == before.vertices + 1U &&
        after.edges == before.edges && after.faces == before.faces);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_duplicate(void)
{
    henka_scene* scene;
    henka_entity parent;
    henka_entity source;
    henka_entity duplicate;
    henka_entity helper;
    henka_transform parent_transform;
    henka_transform source_transform;
    henka_transform duplicate_transform;
    henka_bounds bounds;
    henka_interaction_desc interaction;
    henka_material material;
    const henka_material_asset* material_asset;
    const henka_material_asset* duplicate_material_asset;
    henka_result result;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    parent = henka_scene_create_entity_named(scene, "Parent");
    source = henka_scene_create_entity_named(scene, "Source");
    helper = henka_scene_create_entity_named(scene, "Helper");
    HENKA_TEST_ASSERT(parent != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(helper != HENKA_INVALID_ENTITY);
    parent_transform = henka_transform_identity();
    parent_transform.position = (henka_vec3){10.0f, 0.0f, 0.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene, parent, parent_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_tag(scene, source, "authoring") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene, source, false) == HENKA_SUCCESS);
    source_transform = henka_transform_identity();
    source_transform.position = (henka_vec3){2.0f, 3.0f, 4.0f};
    source_transform.scale = (henka_vec3){2.0f, 1.5f, 0.5f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, source, source_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, source, parent, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    bounds = (henka_bounds){{1.0f, 2.0f, 3.0f}, {0.5f, 0.75f, 1.0f}};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene, source, bounds) == HENKA_SUCCESS);
    interaction = (henka_interaction_desc){true, 7.0f, "Use"};
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction(scene, source, &interaction) == HENKA_SUCCESS);
    material = henka_material_default();
    material.name = "Source Material";
    material.shader = (henka_shader*)(uintptr_t)1U;
    material.metallic = 0.8f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene, source, material) == HENKA_SUCCESS);
    material_asset = (const henka_material_asset*)(uintptr_t)2U;
    HENKA_TEST_ASSERT(henka_scene_set_entity_material_asset(scene, source, material_asset) == HENKA_SUCCESS);

    result = sandbox3d_object_authoring_duplicate_entity(scene, source, "Duplicate", &duplicate);
    HENKA_TEST_ASSERT(result == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(duplicate != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(strcmp(henka_scene_get_entity_name(scene, duplicate), "Duplicate") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_scene_get_entity_tag(scene, duplicate), "authoring") == 0);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_visible(scene, duplicate));
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        scene, duplicate, &duplicate_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(duplicate_transform.position.x, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(duplicate_transform.scale.z, 0.5f, 0.0001f);
    {
        henka_entity duplicate_parent = HENKA_INVALID_ENTITY;
        HENKA_TEST_ASSERT(henka_scene_get_entity_parent(
            scene, duplicate, &duplicate_parent) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(duplicate_parent == parent);
    }
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene, duplicate, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.extents.y, 0.75f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction(scene, duplicate, &interaction) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(interaction.enabled);
    HENKA_TEST_ASSERT(strcmp(interaction.prompt, "Use") == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(scene, duplicate, &material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(material.metallic, 0.8f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset(
        scene, duplicate, &duplicate_material_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(duplicate_material_asset == material_asset);

    duplicate_transform.position.x = 99.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, duplicate, duplicate_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        scene, source, &source_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(source_transform.position.x, 2.0f, 0.0001f);

    HENKA_TEST_ASSERT(sandbox3d_object_authoring_duplicate_entity(scene, helper, "Invalid", &duplicate) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(duplicate == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_object_authoring_duplicate_entity(scene, source, NULL, &duplicate) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(duplicate == HENKA_INVALID_ENTITY);

    henka_scene_destroy(scene);
}

static void henka_test_sandbox3d_object_authoring_source_persistence(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_entity entity;
    henka_authoring_mesh_counts saved_counts;
    henka_authoring_mesh_counts changed_counts;
    henka_authoring_mesh_counts restored_counts;
    henka_mesh* render_mesh = NULL;
    henka_mesh* uv_render_mesh = NULL;
    henka_mesh* render_before_extrude = NULL;
    henka_mesh* render_after_extrude = NULL;
    henka_mesh* previous_mesh = NULL;
    henka_physics_world* physics_world = NULL;
    henka_physics_body_id physics_body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_state physics_state;
    henka_physics_body_desc physics_desc = {0};
    henka_bounds edited_physics_bounds;
    const henka_bounds previous_bounds = {{3.0f, 4.0f, 5.0f}, {0.25f, 0.5f, 0.75f}};
    henka_bounds bounds;
    henka_transform project_transform = henka_transform_identity();
    henka_transform loaded_transform;
    henka_model_data exported_obj = {0};
    const char* exported_obj_path = "build/test_tmp/authoring_object_export.obj";

    config.application_name = "Henka Authoring Persistence Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Authoring Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, entity, previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene, entity, previous_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_face(object) == HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_active_component_id(object) == HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(
        object, "build/test_tmp/authoring_object_empty.hams") == HENKA_SUCCESS);
    /* A scene reopen recreates editable geometry, not only a render mesh. */
    {
        const henka_entity restored_entity=henka_scene_create_entity_named(scene,"Restored native scene object");
        sandbox3d_authoring_object* restored=NULL;
        sandbox3d_authoring_object* rejected=NULL;
        henka_scene_document_object doc=henka_scene_document_object_default();
        const henka_authoring_mesh* checkpoint_mesh=NULL;
        doc.id=1U;
        doc.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
        (void)snprintf(doc.source.path,sizeof(doc.source.path),"authoring_object_empty.hams");
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,restored_entity,
            "build/test_tmp",&doc,8U,&restored)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_geometry(restored,&doc,&checkpoint_mesh)==HENKA_SUCCESS && !checkpoint_mesh);
        henka_mesh* visible=NULL;
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,restored_entity,&visible)==HENKA_SUCCESS && visible);
        henka_scene_document_object missing=doc;
        (void)snprintf(missing.source.path,sizeof(missing.source.path),"missing-native-scene-source.hams");
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,restored_entity,
            "build/test_tmp",&missing,8U,&rejected)!=HENKA_SUCCESS && !rejected);
        henka_mesh* after_failed=NULL;
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,restored_entity,&after_failed)==HENKA_SUCCESS && after_failed==visible);
        henka_authoring_face_id face=HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(sandbox3d_authoring_object_get_mesh(restored),0,&face)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(restored,face,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_extrude_selected_face(restored,0.25f)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_geometry(restored,&doc,&checkpoint_mesh)==HENKA_SUCCESS && checkpoint_mesh);
        sandbox3d_authoring_paint(restored)->image.pixel[0][0]=1U;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_geometry(restored,&doc,&checkpoint_mesh)==HENKA_ERROR_INVALID_STATE && !checkpoint_mesh);
        const char* rich_mesh_path="build/test_tmp/native-scene-rich.hams";
        const char* rich_meta_path="build/test_tmp/native-scene-rich.hmeta";
        henka_authoring_modifier_recipe recipe={0};
        recipe.count=1;
        recipe.items[0]=(henka_authoring_modifier){.type=HENKA_AUTHORING_MODIFIER_ARRAY,
            .axis=HENKA_AUTHORING_MODIFIER_X,.enabled=true,.offset={2,0,0},.copies=2};
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_modifier_recipe(restored,&recipe)==HENKA_SUCCESS);
        sandbox3d_paint* paint=sandbox3d_authoring_paint(restored);
        HENKA_TEST_ASSERT(sandbox3d_layer_change(paint,SANDBOX3D_LAYER_ADD)==HENKA_SUCCESS);
        sandbox3d_active_tile(paint)->pixel[1][2]=7U;
        HENKA_TEST_ASSERT(sandbox3d_layer_change(paint,SANDBOX3D_LAYER_VISIBILITY)==HENKA_SUCCESS);
        henka_settings* metadata=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(restored,&doc,false,
            &checkpoint_mesh,&metadata)==HENKA_SUCCESS && checkpoint_mesh && metadata);
        HENKA_TEST_ASSERT(henka_authoring_mesh_save_file(checkpoint_mesh,rich_mesh_path)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_save_file(metadata,rich_meta_path)==HENKA_SUCCESS);
        (void)snprintf(doc.source.path,sizeof(doc.source.path),"native-scene-rich.hams");
        (void)snprintf(doc.source.native_metadata_path,sizeof(doc.source.native_metadata_path),"native-scene-rich.hmeta");
        sandbox3d_authoring_object_mark_scene_source_saved(restored,&doc,&metadata);
        HENKA_TEST_ASSERT(!metadata);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(restored,&doc,false,
            &checkpoint_mesh,&metadata)==HENKA_SUCCESS && !checkpoint_mesh && !metadata);
        const henka_entity rich_entity=henka_scene_create_entity_named(scene,"Restored rich source");
        sandbox3d_authoring_object* rich=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,rich_entity,
            "build/test_tmp",&doc,8U,&rich)==HENKA_SUCCESS);
        henka_authoring_modifier_recipe reopened_recipe;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_modifier_recipe(rich,&reopened_recipe)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(reopened_recipe.count==1U && reopened_recipe.items[0].copies==2U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_paint(rich)->extra==1U &&
            sandbox3d_authoring_paint(rich)->active==1U &&
            sandbox3d_authoring_paint(rich)->image.pixel[0][0]==1U &&
            sandbox3d_active_tile(sandbox3d_authoring_paint(rich))->pixel[1][2]==7U &&
            sandbox3d_layer_hidden(sandbox3d_authoring_paint(rich),1U));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(rich,&doc,false,
            &checkpoint_mesh,&metadata)==HENKA_SUCCESS && !checkpoint_mesh && !metadata);
        bool checkpoint_matches=false;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_scene_checkpoint_matches(rich,"build/test_tmp",&doc,&checkpoint_matches)==HENKA_SUCCESS && checkpoint_matches);
        /* A valid external edit to the old immutable metadata is not a
         * reason to reuse that changed file silently. The live owner retains
         * its original checkpoint and the altered bytes remain untouched. */
        henka_settings* altered=NULL;
        HENKA_TEST_ASSERT(henka_settings_create(&altered)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_load_file(altered,rich_meta_path)==HENKA_SUCCESS);
        const char* original_row=henka_settings_get_string(altered,"paint64.row0",NULL);
        char changed_row[SANDBOX3D_TILE+1];
        HENKA_TEST_ASSERT(original_row && strlen(original_row)==SANDBOX3D_TILE);
        memcpy(changed_row,original_row,sizeof(changed_row));changed_row[0]='2';
        HENKA_TEST_ASSERT(henka_settings_set_string(altered,"paint64.row0",changed_row)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_save_file(altered,rich_meta_path)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_scene_checkpoint_matches(rich,"build/test_tmp",&doc,&checkpoint_matches)==HENKA_SUCCESS && !checkpoint_matches);
        HENKA_TEST_ASSERT(henka_settings_load_file(altered,rich_meta_path)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!strcmp(henka_settings_get_string(altered,"paint64.row0",""),changed_row));
        henka_settings_destroy(altered);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(rich,&doc,true,&checkpoint_mesh,&metadata)==HENKA_SUCCESS && checkpoint_mesh && metadata);
        HENKA_TEST_ASSERT(henka_settings_save_file(metadata,rich_meta_path)==HENKA_SUCCESS);
        henka_settings_destroy(metadata);metadata=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_scene_checkpoint_matches(rich,"build/test_tmp",&doc,&checkpoint_matches)==HENKA_SUCCESS && checkpoint_matches);

        henka_skeleton saved_rig={0};
        henka_skeleton_bone joint={0};
        joint.parent=HENKA_SKELETON_NO_PARENT;
        joint.rest=henka_transform_identity();
        joint.length=1.25f;
        (void)snprintf(joint.name,sizeof(joint.name),"root");
        uint32_t joint_index=0;
        HENKA_TEST_ASSERT(henka_skeleton_append(&saved_rig,&joint,&joint_index)==HENKA_SUCCESS);
        joint.parent=joint_index;
        joint.rest.position.y=joint.length;
        (void)snprintf(joint.name,sizeof(joint.name),"tip");
        HENKA_TEST_ASSERT(henka_skeleton_append(&saved_rig,&joint,&joint_index)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(rich,&saved_rig)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(rich,&doc,false,
            &checkpoint_mesh,&metadata)==HENKA_SUCCESS && checkpoint_mesh && metadata);
        henka_scene_document_object rig_doc=doc;
        const char* rig_file="build/test_tmp/native-scene-rig.hmeta";
        (void)snprintf(rig_doc.source.native_metadata_path,sizeof(rig_doc.source.native_metadata_path),"native-scene-rig.hmeta");
        HENKA_TEST_ASSERT(henka_settings_save_file(metadata,rig_file)==HENKA_SUCCESS);
        const henka_entity rig_entity=henka_scene_create_entity_named(scene,"Rig reopen");
        sandbox3d_authoring_object* rig_copy=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,rig_entity,
            "build/test_tmp",&rig_doc,8U,&rig_copy)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_skeletal_rigs_match(&saved_rig,sandbox3d_authoring_object_get_rig(rig_copy)));
        HENKA_TEST_ASSERT(sandbox3d_layer_hidden(sandbox3d_authoring_paint(rig_copy),1U));
        HENKA_TEST_ASSERT(henka_settings_set_string(metadata,"skeleton.count","ffffffff")==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_save_file(metadata,rig_file)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,rig_entity,
            "build/test_tmp",&rig_doc,8U,&rejected)!=HENKA_SUCCESS && !rejected);
        HENKA_TEST_ASSERT(henka_skeletal_rigs_match(&saved_rig,sandbox3d_authoring_object_get_rig(rig_copy)));
        henka_settings_destroy(metadata);metadata=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(rig_copy,&rig_doc,false,
            &checkpoint_mesh,&metadata)==HENKA_SUCCESS && !checkpoint_mesh && !metadata);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_bind_skin(rig_copy,2U)==HENKA_SUCCESS);
        henka_authoring_vertex_id weighted_id;
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(
            sandbox3d_authoring_object_get_mesh(rig_copy),0U,&weighted_id)==HENKA_SUCCESS);
        const henka_skin_influence manual[]={{0U,0.125f},{1U,0.875f}};
        const henka_skin_weights edited={2U,manual};
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_skin_weights(rig_copy,weighted_id,&edited)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(rig_copy,&rig_doc,false,
            &checkpoint_mesh,&metadata)==HENKA_SUCCESS && checkpoint_mesh && metadata);
        HENKA_TEST_ASSERT(henka_settings_save_file(metadata,rig_file)==HENKA_SUCCESS);
        const henka_entity bound_entity=henka_scene_create_entity_named(scene,"Weight reopen");
        sandbox3d_authoring_object* bound_copy=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,bound_entity,
            "build/test_tmp",&rig_doc,8U,&bound_copy)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_skin_binding_is_current(bound_copy));
        henka_skin_weights reopened_weights={0};
        HENKA_TEST_ASSERT(henka_skin_binding_get_weights(sandbox3d_authoring_object_get_skin_binding(bound_copy),
            weighted_id,&reopened_weights)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(reopened_weights.count==2U && reopened_weights.influences[0].weight==0.125f &&
            reopened_weights.influences[1].bone==1U && reopened_weights.influences[1].weight==0.875f);
        HENKA_TEST_ASSERT(henka_settings_set_string(metadata,"skin.words.0","broken")==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_save_file(metadata,rig_file)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,bound_entity,
            "build/test_tmp",&rig_doc,8U,&rejected)!=HENKA_SUCCESS && !rejected);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_skin_binding_is_current(bound_copy));
        henka_settings_destroy(metadata);metadata=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_clip(bound_copy,15U)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_append_clip_slot(bound_copy)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(bound_copy,8U)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_clip(bound_copy,100U)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_record_clip_key(bound_copy,1U,0U,HENKA_SKELETAL_LINEAR)==HENKA_SUCCESS);
        henka_skeleton_pose animated_pose={0};
        HENKA_TEST_ASSERT(henka_skeleton_rest_pose(&saved_rig,&animated_pose)==HENKA_SUCCESS);
        animated_pose.local[1].position.x=2.0f;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_skin(bound_copy,&animated_pose)==HENKA_SUCCESS);
        henka_skeleton_pose_destroy(&animated_pose);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_record_clip_key(bound_copy,1U,100U,HENKA_SKELETAL_STEP)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(bound_copy,&rig_doc,false,
            &checkpoint_mesh,&metadata)==HENKA_ERROR_INVALID_STATE && !metadata);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(bound_copy)==HENKA_SUCCESS);
        /* A configured gameplay slot is not the editor's current slot. */
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_startup_clip(
            bound_copy,true,7U,HENKA_SKELETAL_LOOP)==HENKA_ERROR_INVALID_STATE);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_startup_clip(
            bound_copy,true,0U,HENKA_SKELETAL_PING_PONG)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip_slot(bound_copy)==8U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_unbind_skin(bound_copy)==HENKA_ERROR_INVALID_STATE);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(bound_copy,&rig_doc,false,
            &checkpoint_mesh,&metadata)==HENKA_SUCCESS && checkpoint_mesh && metadata);
        HENKA_TEST_ASSERT(henka_settings_save_file(metadata,rig_file)==HENKA_SUCCESS);
        const henka_entity animated_entity=henka_scene_create_entity_named(scene,"Clip reopen");
        sandbox3d_authoring_object* animated=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,animated_entity,
            "build/test_tmp",&rig_doc,8U,&animated)==HENKA_SUCCESS);
        bool startup_enabled=false;size_t startup_slot=SIZE_MAX;
        henka_skeletal_playback startup_mode=HENKA_SKELETAL_CLAMP;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_startup_clip(animated,&startup_enabled,
            &startup_slot,&startup_mode)==HENKA_SUCCESS && startup_enabled && startup_slot==0U &&
            startup_mode==HENKA_SKELETAL_PING_PONG);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(animated,0U)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_discard_clip(animated)==HENKA_ERROR_INVALID_STATE);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_clip_slot(animated,8U)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip_slot_count(animated)==9U &&
            sandbox3d_authoring_object_get_clip_slot(animated)==8U &&
            sandbox3d_authoring_object_get_clip_at(animated,0U) &&
            !sandbox3d_authoring_object_get_clip_at(animated,7U));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_clip(animated,
            sandbox3d_authoring_object_get_clip(animated),50U,HENKA_SKELETAL_CLAMP)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(sandbox3d_authoring_object_borrow_skin_preview_pose(animated)->local[1].position.x,1.0f,1e-6f);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(animated)==HENKA_SUCCESS);
        const char* animated_project="build/test_tmp/animated-project.henka";
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_project(animated,animated_project,
            "build/test_tmp/animated-project.hams")==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_discard_clip(animated)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!sandbox3d_authoring_object_get_clip(animated));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(animated,animated_project)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_startup_clip(animated,&startup_enabled,
            &startup_slot,&startup_mode)==HENKA_SUCCESS && startup_enabled && startup_slot==0U &&
            startup_mode==HENKA_SKELETAL_PING_PONG);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip(animated) &&
            sandbox3d_authoring_object_skin_binding_is_current(animated));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_clip(animated,
            sandbox3d_authoring_object_get_clip(animated),50U,HENKA_SKELETAL_CLAMP)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(sandbox3d_authoring_object_borrow_skin_preview_pose(animated)->local[1].position.x,1.0f,1e-6f);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(animated)==HENKA_SUCCESS);
        henka_settings* damaged_project=NULL;
        HENKA_TEST_ASSERT(henka_settings_create(&damaged_project)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_load_file(damaged_project,animated_project)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_remove(damaged_project,"editable.animation.slot.8.key.1")==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_save_file(damaged_project,animated_project)==HENKA_SUCCESS);
        henka_settings_destroy(damaged_project);
        const henka_skeletal_clip* kept_clip=sandbox3d_authoring_object_get_clip(animated);
        const henka_skin_binding* kept_binding=sandbox3d_authoring_object_get_skin_binding(animated);
        const uint64_t kept_revision=henka_scene_get_render_revision(scene);
        const size_t kept_allocations=henka_memory_get_allocation_count();
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(animated,animated_project)==HENKA_ERROR_ASSET_SOURCE);
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==kept_allocations);
        HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene)==kept_revision);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_clip(animated)==kept_clip);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_skin_binding(animated)==kept_binding);
        HENKA_TEST_ASSERT(remove(animated_project)==0);
        HENKA_TEST_ASSERT(remove(sandbox3d_authoring_object_get_source_path(animated))==0);
        HENKA_TEST_ASSERT(henka_settings_remove(metadata,"animation.slot.8.key.1")==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_save_file(metadata,rig_file)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,animated_entity,
            "build/test_tmp",&rig_doc,8U,&rejected)!=HENKA_SUCCESS && !rejected);
        henka_settings_destroy(metadata);metadata=NULL;
        sandbox3d_authoring_object_destroy(animated);
        sandbox3d_authoring_object_destroy(bound_copy);
        sandbox3d_authoring_object_destroy(rig_copy);
        henka_skeleton_destroy(&saved_rig);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_rig(rich,&saved_rig)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(remove(rig_file)==0);
        sandbox3d_active_tile(sandbox3d_authoring_paint(rich))->pixel[1][2]=8U;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_scene_source_snapshot(rich,&doc,false,
            &checkpoint_mesh,&metadata)==HENKA_SUCCESS && checkpoint_mesh && metadata);
        henka_settings_destroy(metadata); metadata=NULL;
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,rich_entity,&visible)==HENKA_SUCCESS && visible);
        missing=doc;
        (void)snprintf(missing.source.native_metadata_path,sizeof(missing.source.native_metadata_path),"missing-native-scene-source.hmeta");
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,rich_entity,
            "build/test_tmp",&missing,8U,&rejected)!=HENKA_SUCCESS && !rejected);
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,rich_entity,&after_failed)==HENKA_SUCCESS && after_failed==visible);
        HENKA_TEST_ASSERT(henka_settings_create(&metadata)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_load_file(metadata,rich_meta_path)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_set_string(metadata,"unknown.field","reject loss")==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_settings_save_file(metadata,rich_meta_path)==HENKA_SUCCESS);
        henka_settings_destroy(metadata); metadata=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,rich_entity,
            "build/test_tmp",&doc,8U,&rejected)!=HENKA_SUCCESS && !rejected);
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,rich_entity,&after_failed)==HENKA_SUCCESS && after_failed==visible);
        henka_test_destroy_authoring_object(scene,rich_entity,rich);
        (void)remove(rich_mesh_path);
        (void)remove(rich_meta_path);
        henka_test_destroy_authoring_object(scene,restored_entity,restored);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_obj(
        object, exported_obj_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_model_data_load_obj(
        exported_obj_path, &exported_obj) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(exported_obj.vertex_count > 0U && exported_obj.index_count > 0U);
    henka_model_data_destroy(&exported_obj);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(
        object, "build/test_tmp/authoring_object_empty.hams") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_face(object) == HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_active_component_id(object) == HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(henka_physics_world_create(&physics_world) == HENKA_SUCCESS);
    physics_desc.type = HENKA_PHYSICS_BODY_STATIC;
    physics_desc.transform = henka_transform_identity();
    physics_desc.mass = 1.0f;
    physics_desc.material = henka_physics_material_default();
    physics_desc.collider = henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f});
    physics_desc.linked_scene = scene;
    physics_desc.linked_entity = entity;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        physics_world, &physics_desc, &physics_body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bind_physics(
        object, physics_world, physics_body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        physics_world, physics_body, &physics_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(physics_state.collider.data.box.half_extents.x, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_region(
        object, 17U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),
        sandbox3d_authoring_object_get_selected_face(object))->material_region == 17U);
    {
        uint32_t minimum_region = UINT32_MAX;
        uint32_t maximum_region = 0U;
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_render_material_region_range(
                object, &minimum_region, &maximum_region) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(minimum_region == 0U && maximum_region == 17U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),
        sandbox3d_authoring_object_get_selected_face(object))->material_region != 17U);
    {
        uint32_t minimum_region = UINT32_MAX;
        uint32_t maximum_region = 0U;
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_render_material_region_range(
                object, &minimum_region, &maximum_region) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(minimum_region == 0U && maximum_region == 0U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),
        sandbox3d_authoring_object_get_selected_face(object))->material_region == 17U);
    {
        uint32_t minimum_region = UINT32_MAX;
        uint32_t maximum_region = 0U;
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_render_material_region_range(
                object, &minimum_region, &maximum_region) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(minimum_region == 0U && maximum_region == 17U);
    }
    {
        const henka_ray pick_ray = {{0.0f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f}};
        const henka_ray miss_ray = {{0.0f, 0.0f, 5.0f}, {0.0f, 1.0f, 0.0f}};
        henka_authoring_face_id picked_face;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_pick_face(object, pick_ray, 100.0f) == HENKA_SUCCESS);
        picked_face = sandbox3d_authoring_object_get_selected_face(object);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), picked_face) != NULL);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_pick_face(object, miss_ray, 100.0f) != HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == picked_face);
        {
            const henka_authoring_face* before_face = henka_authoring_mesh_get_face(
                sandbox3d_authoring_object_get_mesh(object), picked_face);
            henka_authoring_vertex_id before_vertices[4];
            henka_authoring_edge_id before_edges[4];
            henka_vec2 before_uvs[4];
            size_t corner;
            HENKA_TEST_ASSERT(before_face != NULL && before_face->corner_count == 4U);
            for (corner = 0U; corner < 4U; ++corner)
            {
                before_vertices[corner] = before_face->vertices[corner];
                before_edges[corner] = before_face->edges[corner];
                before_uvs[corner] = before_face->uvs[corner];
            }
            HENKA_TEST_ASSERT(
                sandbox3d_authoring_object_flip_selected_face(object) == HENKA_SUCCESS);
            {
                const henka_authoring_face* flipped_face = henka_authoring_mesh_get_face(
                    sandbox3d_authoring_object_get_mesh(object), picked_face);
                HENKA_TEST_ASSERT(flipped_face != NULL && henka_authoring_mesh_validate(
                    sandbox3d_authoring_object_get_mesh(object)));
                for (corner = 0U; corner < 4U; ++corner)
                {
                    const size_t source_corner = corner == 0U ? 0U : 4U - corner;
                    const size_t source_edge = 3U - corner;
                    HENKA_TEST_ASSERT(
                        flipped_face->vertices[corner] == before_vertices[source_corner] &&
                        flipped_face->edges[corner] == before_edges[source_edge] &&
                        flipped_face->uvs[corner].x == before_uvs[source_corner].x &&
                        flipped_face->uvs[corner].y == before_uvs[source_corner].y);
                }
            }
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
            {
                const henka_authoring_face* restored_face = henka_authoring_mesh_get_face(
                    sandbox3d_authoring_object_get_mesh(object), picked_face);
                HENKA_TEST_ASSERT(restored_face != NULL);
                for (corner = 0U; corner < 4U; ++corner)
                {
                    HENKA_TEST_ASSERT(
                        restored_face->vertices[corner] == before_vertices[corner] &&
                        restored_face->edges[corner] == before_edges[corner] &&
                        restored_face->uvs[corner].x == before_uvs[corner].x &&
                        restored_face->uvs[corner].y == before_uvs[corner].y);
                }
            }
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
        }
        {
            const henka_authoring_face_id selected_before_extrude = picked_face;
            henka_authoring_face_id selected_after_extrude;
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_extrude_selected_face(object, 0.125f) == HENKA_SUCCESS);
            selected_after_extrude = sandbox3d_authoring_object_get_selected_face(object);
            HENKA_TEST_ASSERT(selected_after_extrude != selected_before_extrude);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
                sandbox3d_authoring_object_get_mesh(object), selected_after_extrude) != NULL);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_before_extrude);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
                sandbox3d_authoring_object_get_mesh(object), selected_before_extrude) != NULL);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_after_extrude);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
                sandbox3d_authoring_object_get_mesh(object), selected_after_extrude) != NULL);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_region(object, 23U) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) != HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == selected_before_extrude);
        }
        {
            henka_authoring_mesh_counts before_multi_extrude;
            henka_authoring_mesh_counts after_multi_extrude;
            uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
            uint32_t selected_id_two = HENKA_AUTHORING_INVALID_ID;
            sandbox3d_authoring_object_set_selection_mode(
                object, SANDBOX3D_AUTHORING_SELECTION_FACE);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 3U, true) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_faces_material_region(
                object, 31U) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
                sandbox3d_authoring_object_get_mesh(object), 1U)->material_region == 31U);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
                sandbox3d_authoring_object_get_mesh(object), 3U)->material_region == 31U);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 3U, true) == HENKA_SUCCESS);
            before_multi_extrude = henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(object));
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_extrude_selected_faces(
                object, 0.125f) == HENKA_SUCCESS);
            after_multi_extrude = henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(object));
            HENKA_TEST_ASSERT(after_multi_extrude.faces > before_multi_extrude.faces);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
                object, 0U, &selected_id) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
                object, 1U, &selected_id_two) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(selected_id < selected_id_two);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
                sandbox3d_authoring_object_get_mesh(object), selected_id) != NULL);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
                sandbox3d_authoring_object_get_mesh(object), selected_id_two) != NULL);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(object)).faces == before_multi_extrude.faces);
        }
        {
            const henka_authoring_mesh_counts before_bevel = henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(object));
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_bevel_selected_face(object, 0.1f) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(object)).faces > before_bevel.faces);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_subdivide_selected_face(object) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(object)).vertices > before_bevel.vertices);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
        }
    }

    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_project_selected_face_uv(
        object, HENKA_AUTHORING_UV_PROJECT_Z) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_face_uvs_are_finite(
        sandbox3d_authoring_object_get_mesh(object),
        sandbox3d_authoring_object_get_selected_face(object)));
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &uv_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(uv_render_mesh != NULL && uv_render_mesh != render_mesh);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_pack_selected_face_uv(object, 0.02f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &render_before_extrude) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_extrude_selected_face(object, 0.25f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &render_after_extrude) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_before_extrude != NULL &&
        render_after_extrude != NULL &&
        render_after_extrude != render_before_extrude);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        scene, entity, &edited_physics_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        physics_world, physics_body, &physics_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        physics_state.collider.data.box.half_extents.x, edited_physics_bounds.extents.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        physics_state.collider.data.box.half_extents.y, edited_physics_bounds.extents.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        physics_state.collider.data.box.half_extents.z, edited_physics_bounds.extents.z, 0.0001f);
    saved_counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(object, "build/test_tmp/authoring_object_source.hams") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_inset_selected_face(object, 0.75f) == HENKA_SUCCESS);
    changed_counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(changed_counts.faces != saved_counts.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(object, "build/test_tmp/authoring_object_source.hams") == HENKA_SUCCESS);
    restored_counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(restored_counts.faces == saved_counts.faces);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),
        sandbox3d_authoring_object_get_selected_face(object)) != NULL);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_mesh != NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene, entity, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(bounds.extents.x > 0.0f && bounds.extents.y > 0.0f && bounds.extents.z > 0.0f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(object, "build/test_tmp/authoring_object_missing.hams") != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces == saved_counts.faces);

    project_transform.position = (henka_vec3){6.0f, 7.0f, 8.0f};
    project_transform.scale = (henka_vec3){1.25f, 0.75f, 1.5f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, entity, project_transform) == HENKA_SUCCESS);
    sandbox3d_authoring_paint(object)->image.pixel[12][21]=4;
    sandbox3d_paint* layers = sandbox3d_authoring_paint(object);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(layers,SANDBOX3D_LAYER_ADD)==HENKA_SUCCESS);
    sandbox3d_tile overlay = {0};
    overlay.pixel[5][7] = 14;
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(layers,&overlay)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(layers,SANDBOX3D_LAYER_VISIBILITY)==HENKA_SUCCESS);
    const char* layered = "build/test_tmp/authoring_layered.henka";
    henka_transform mirrored = project_transform;
    mirrored.scale.z = -1.5f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, entity, mirrored)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_project(object,layered,
        "build/test_tmp/authoring_layered.hams")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(layers,SANDBOX3D_LAYER_DELETE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(object,layered)==HENKA_SUCCESS);
    henka_transform reopened;
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&reopened)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(reopened.scale.z,-1.5f,1e-6f);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entity,project_transform)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(layers->extra==1 && layers->active==1 && layers->layers[0]->hidden);
    HENKA_TEST_ASSERT(layers->layers[0]->image.pixel[5][7]==14 && layers->image.pixel[12][21]==4);
    HENKA_TEST_ASSERT(!layers->undo && !layers->redo);
    HENKA_TEST_ASSERT(remove(layered)==0);
    HENKA_TEST_ASSERT(remove(sandbox3d_authoring_object_get_source_path(object))==0);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(layers,SANDBOX3D_LAYER_DELETE)==HENKA_SUCCESS);
    henka_authoring_modifier_recipe saved_recipe={0};
    saved_recipe.count=1;
    saved_recipe.items[0].type=HENKA_AUTHORING_MODIFIER_REFINE;
    saved_recipe.items[0].enabled=true;
    saved_recipe.items[0].amount=0.125f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_modifier_recipe(object,&saved_recipe)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_project(
        object,
        "build/test_tmp/authoring_project.henka",
        "build/test_tmp/authoring_project.hams") == HENKA_SUCCESS);
    char committed_source[512];
    const char* source_prefix="build/test_tmp/authoring_project.hams.g";
    HENKA_TEST_ASSERT(strncmp(sandbox3d_authoring_object_get_source_path(object),
        source_prefix,strlen(source_prefix))==0);
    HENKA_TEST_ASSERT(strlen(sandbox3d_authoring_object_get_source_path(object))<sizeof(committed_source));
    (void)snprintf(committed_source,sizeof(committed_source),"%s",
        sandbox3d_authoring_object_get_source_path(object));
    const char* manifest="build/test_tmp/authoring_project.henka";
    const char* manifest_snapshot="build/test_tmp/authoring_project_snapshot.henka";
    const char* source_snapshot="build/test_tmp/authoring_project_snapshot.hams";
    henka_settings* snapshot=NULL;
    HENKA_TEST_ASSERT(henka_settings_create(&snapshot)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_load_file(snapshot,manifest)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(snapshot,manifest_snapshot)==HENKA_SUCCESS);
    henka_settings_destroy(snapshot);
    HENKA_TEST_ASSERT(henka_authoring_mesh_save_file(sandbox3d_authoring_object_get_mesh(object),
        source_snapshot)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_inset_selected_face(object,0.75f)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_project(object,manifest,manifest)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_project(object,manifest,
        "build/test_tmp/./authoring_project.henka")!=HENKA_SUCCESS);
    for (size_t budget=0U;budget<16U;++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result rejected=sandbox3d_authoring_object_save_project(object,manifest,
            "build/test_tmp/authoring_project.hams");
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(rejected!=HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_test_saved_files_equal(manifest,manifest_snapshot));
        HENKA_TEST_ASSERT(henka_test_saved_files_equal(committed_source,source_snapshot));
        HENKA_TEST_ASSERT(strcmp(sandbox3d_authoring_object_get_source_path(object),committed_source)==0);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(remove(manifest_snapshot)==0);
    HENKA_TEST_ASSERT(remove(source_snapshot)==0);
    sandbox3d_tile empty_tile = {0};
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(sandbox3d_authoring_paint(object), &empty_tile) == HENKA_SUCCESS);
    saved_recipe.count=0;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_modifier_recipe(object,&saved_recipe)==HENKA_SUCCESS);
    project_transform.position.x = 42.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, entity, project_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(
        object, "build/test_tmp/authoring_project.henka") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_modifier_recipe(object,&saved_recipe)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_paint(object)->image.pixel[12][21]==4);
    HENKA_TEST_ASSERT(!sandbox3d_paint_move_history(sandbox3d_authoring_paint(object), true));
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(sandbox3d_authoring_paint(object), &empty_tile) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(sandbox3d_authoring_paint(object), true));
    HENKA_TEST_ASSERT(saved_recipe.count==1 && saved_recipe.items[0].type==HENKA_AUTHORING_MODIFIER_REFINE &&
        saved_recipe.items[0].amount==0.125f);
    henka_settings* project_settings=NULL;
    const char* fixture="build/test_tmp/authoring_project_compat.henka";
    HENKA_TEST_ASSERT(henka_settings_create(&project_settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_load_file(project_settings,"build/test_tmp/authoring_project.henka")==HENKA_SUCCESS);
    const uint64_t before_invalid = henka_scene_get_render_revision(scene);
    HENKA_TEST_ASSERT(henka_settings_set_string(project_settings,"entity.visible","damaged")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(project_settings,fixture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(object,fixture)==HENKA_ERROR_ASSET_SOURCE);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene)==before_invalid);
    HENKA_TEST_ASSERT(henka_settings_remove(project_settings,"entity.visible")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(project_settings,fixture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(object,fixture)==HENKA_ERROR_ASSET_SOURCE);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene)==before_invalid);
    HENKA_TEST_ASSERT(henka_settings_load_file(project_settings,manifest)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_string(project_settings,"paint64.row63","broken")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(project_settings,fixture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(object,fixture)==HENKA_ERROR_ASSET_SOURCE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_paint(object)->image.pixel[12][21]==4);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(sandbox3d_authoring_paint(object), false));
    HENKA_TEST_ASSERT(sandbox3d_authoring_paint(object)->image.pixel[12][21] == 0);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(sandbox3d_authoring_paint(object), true));
    HENKA_TEST_ASSERT(henka_settings_load_file(project_settings,manifest)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_string(project_settings,"project.source_path",
        "build/test_tmp/authoring_project_missing_source_regression.hams")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(project_settings,fixture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_inset_selected_face(object,0.75f)==HENKA_SUCCESS);
    const uint64_t geometry_before=sandbox3d_authoring_object_get_geometry_revision(object);
    const uint64_t scene_before=henka_scene_get_render_revision(scene);
    const henka_authoring_face_id selected_before=sandbox3d_authoring_object_get_selected_face(object);
    const size_t allocations_before_load=henka_memory_get_allocation_count();
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(object,fixture)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations_before_load);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==geometry_before);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene)==scene_before);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object)==selected_before);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_load_file(project_settings,manifest)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_int(project_settings,"project.version",1)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(project_settings,fixture)==HENKA_SUCCESS);
    henka_settings_destroy(project_settings);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(object,fixture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_paint(object)->image.pixel[12][21]==0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_modifier_recipe(object,&saved_recipe)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(saved_recipe.count==0);
    HENKA_TEST_ASSERT(remove(fixture)==0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, entity, &loaded_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_transform.position.x, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_transform.scale.y, 0.75f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_load_project(
        object, "build/test_tmp/authoring_project_missing.henka") != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, entity, &loaded_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_transform.position.x, 6.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        physics_world, physics_body, &physics_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(physics_state.collider.data.box.half_extents.y, bounds.extents.y, 0.0001f);
    sandbox3d_authoring_object_unbind_physics(object);
    sandbox3d_authoring_object_destroy(object);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(physics_world, physics_body) == HENKA_SUCCESS);
    henka_physics_world_destroy(physics_world);
    HENKA_TEST_ASSERT(remove(manifest)==0);
    HENKA_TEST_ASSERT(remove(committed_source)==0);
    remove(exported_obj_path);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_mesh == previous_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene, entity, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.x, previous_bounds.center.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.y, previous_bounds.center.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.z, previous_bounds.center.z, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.extents.x, previous_bounds.extents.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.extents.y, previous_bounds.extents.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.extents.z, previous_bounds.extents.z, 0.0001f);
    henka_mesh_destroy(previous_mesh);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

#define HENKA_TEST_ASSERT_CLEANUP(condition)                                                             \
    do                                                                                                  \
    {                                                                                                   \
        if (!(condition))                                                                               \
        {                                                                                               \
            fprintf(stderr, "assertion failed at %s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            ++g_henka_test_failures;                                                                    \
            goto cleanup;                                                                               \
        }                                                                                               \
    } while (0)

/* This test owns engine and filesystem resources, so every failed assertion
 * must pass through its cleanup path instead of returning from the test. */
#undef HENKA_TEST_ASSERT
#define HENKA_TEST_ASSERT(condition) HENKA_TEST_ASSERT_CLEANUP(condition)

static void henka_test_sandbox3d_object_authoring_face_material_bindings(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* assets = NULL;
    henka_shader* shader = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_material red = henka_material_default();
    henka_material blue = henka_material_default();
    henka_material transient = henka_material_default();
    henka_material resolved_red;
    henka_material resolved_blue;
    henka_material_asset* red_asset = NULL;
    henka_material_asset* blue_asset = NULL;
    henka_material_asset* runtime_asset = NULL;
    henka_entity entity;
    henka_mesh* render_before_rejected_assignment = NULL;
    henka_mesh* render_after_rejected_assignment = NULL;
    henka_mesh* published_mesh = NULL;
    henka_authoring_material_slot_id red_slot = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot_id blue_slot = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot_id actual_slot = HENKA_AUTHORING_INVALID_ID;
    const char* actual_path = NULL;
    uint64_t material_revision = 0U;
    bool instance_material_overridden = true;
    bool found_red_draw_section = false;
    bool found_blue_draw_section = false;
    size_t draw_section_index;
    const char* red_path = "build/test_tmp/authoring-region-red.material";
    const char* blue_path = "build/test_tmp/authoring-region-blue.material";
    const char* mesh_path = "build/test_tmp/authoring-region-materials.hams";

    config.application_name = "Henka Authoring Region Material Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    assets = henka_engine_get_asset_manager(engine);
    HENKA_TEST_ASSERT(assets != NULL);
    HENKA_TEST_ASSERT(henka_assets_load_shader(
        assets,
        "assets/shaders/basic_lit.vert",
        "assets/shaders/basic_lit.frag",
        &shader) == HENKA_SUCCESS);

    red.shader = shader;
    red.name = "Shared Region Material Name";
    red.base_color = (henka_vec4){0.9f, 0.12f, 0.08f, 1.0f};
    blue.shader = shader;
    blue.name = "Shared Region Material Name";
    blue.base_color = (henka_vec4){0.08f, 0.2f, 0.92f, 1.0f};
    transient = red;
    HENKA_TEST_ASSERT(henka_assets_save_native_material_file(
        assets, ".", red_path, &red) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_save_native_material_file(
        assets, ".", blue_path, &blue) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_load_native_material_asset(
        assets, ".", red_path, &red, &red_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_load_native_material_asset(
        assets, ".", blue_path, &blue, &blue_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_adopt_runtime_material(
        assets, "session-only-region-material", &transient, &runtime_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_material(
        red_asset, &resolved_red) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_material(
        blue_asset, &resolved_blue) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(resolved_red.name != NULL && resolved_blue.name != NULL &&
        strcmp(resolved_red.name, resolved_blue.name) == 0);

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Multi Material Authoring Mesh");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_region(
        object, 17U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &render_before_rejected_assignment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_asset(
        object, runtime_asset) == HENKA_ERROR_ASSET_SOURCE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == 1U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &render_after_rejected_assignment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_after_rejected_assignment == render_before_rejected_assignment);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_region_material_slot(
        sandbox3d_authoring_object_get_mesh(object), 17U, &actual_slot) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual_slot == HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_asset(
        object, red_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_region_material_slot(
        sandbox3d_authoring_object_get_mesh(object), 17U, &red_slot) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(red_slot != HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_material_slot_path(
        sandbox3d_authoring_object_get_mesh(object), red_slot, &actual_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual_path != NULL && strcmp(actual_path, red_path) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 2U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_region(
        object, 29U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_asset(
        object, blue_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_region_material_slot(
        sandbox3d_authoring_object_get_mesh(object), 29U, &blue_slot) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(blue_slot != red_slot);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_material_slot_path(
        sandbox3d_authoring_object_get_mesh(object), blue_slot, &actual_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual_path != NULL && strcmp(actual_path, blue_path) == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &published_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(published_mesh != NULL && published_mesh->part_count > 0U &&
        published_mesh->parts[0].draw_sections != NULL);
    for (draw_section_index = 0U;
         draw_section_index < published_mesh->parts[0].draw_section_count;
         ++draw_section_index)
    {
        const henka_mesh_draw_section* section =
            &published_mesh->parts[0].draw_sections[draw_section_index];
        if (section->material_slot_id == red_slot && section->material_asset == red_asset)
        {
            found_red_draw_section = true;
        }
        if (section->material_slot_id == blue_slot && section->material_asset == blue_asset)
        {
            found_blue_draw_section = true;
        }
    }
    HENKA_TEST_ASSERT(found_red_draw_section && found_blue_draw_section);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 3U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_region(
        object, 31U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_asset(
        object, red_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_region_material_slot(
        sandbox3d_authoring_object_get_mesh(object), 31U, &actual_slot) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual_slot == red_slot);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_material_slot_count(
        sandbox3d_authoring_object_get_mesh(object)) == 3U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset_state(
        scene, entity, &material_revision, &instance_material_overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!instance_material_overridden);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(object, mesh_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(object, mesh_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_region_material_slot(
        sandbox3d_authoring_object_get_mesh(object), 17U, &actual_slot) == HENKA_SUCCESS &&
        actual_slot == red_slot);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_region_material_slot(
        sandbox3d_authoring_object_get_mesh(object), 29U, &actual_slot) == HENKA_SUCCESS &&
        actual_slot == blue_slot);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_material_slot_count(
        sandbox3d_authoring_object_get_mesh(object)) == 3U);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 4U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_region(
        object, 41U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_face_material_asset(
        object, blue_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_region_material_slot(
        sandbox3d_authoring_object_get_mesh(object), 41U, &actual_slot) == HENKA_SUCCESS &&
        actual_slot == blue_slot);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_region_material_slot(
        sandbox3d_authoring_object_get_mesh(object), 41U, &actual_slot) == HENKA_SUCCESS &&
        actual_slot == HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_region_material_slot(
        sandbox3d_authoring_object_get_mesh(object), 41U, &actual_slot) == HENKA_SUCCESS &&
        actual_slot == blue_slot);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset_state(
        scene, entity, &material_revision, &instance_material_overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!instance_material_overridden);

cleanup:
    if (object != NULL) sandbox3d_authoring_object_destroy(object);
    if (scene != NULL) henka_scene_destroy(scene);
    if (engine != NULL) henka_engine_destroy(engine);
    (void)remove(red_path);
    (void)remove(blue_path);
    (void)remove(mesh_path);
}

#undef HENKA_TEST_ASSERT
#define HENKA_TEST_ASSERT(condition)                                                                    \
    do                                                                                                  \
    {                                                                                                   \
        if (!(condition))                                                                               \
        {                                                                                               \
            fprintf(stderr, "assertion failed at %s:%d: %s\n", __FILE__, __LINE__, #condition);       \
            ++g_henka_test_failures;                                                                    \
            return;                                                                                     \
        }                                                                                               \
    } while (0)
#undef HENKA_TEST_ASSERT_CLEANUP

static void henka_test_sandbox3d_object_authoring_clone_bridge(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* source_object = NULL;
    sandbox3d_authoring_object* clone_object = NULL;
    henka_authoring_mesh* source_clone = NULL;
    henka_entity source_entity;
    henka_entity clone_entity;
    henka_mesh* clone_previous_mesh = NULL;
    henka_mesh* clone_render_mesh = NULL;
    henka_authoring_mesh_counts source_counts;

    config.application_name = "Henka Authoring Clone Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    source_entity = henka_scene_create_entity_named(scene, "Authoring Source");
    clone_entity = henka_scene_create_entity_named(scene, "Authoring Clone");
    HENKA_TEST_ASSERT(source_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(clone_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &clone_previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, clone_entity, clone_previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, source_entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &source_object) == HENKA_SUCCESS);
    source_counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(source_object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_clone(
        sandbox3d_authoring_object_get_mesh(source_object), &source_clone) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, clone_entity, source_clone, 8U, &clone_object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source_clone);
    source_clone = NULL;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(clone_object)).faces == source_counts.faces);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, clone_entity, &clone_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(clone_render_mesh != clone_previous_mesh);
    sandbox3d_authoring_object_set_selection_mode(clone_object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(clone_object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_selected_components(
        clone_object, (henka_vec3){0.25f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(source_object), 1U)->position.x !=
        henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(clone_object), 1U)->position.x);
    sandbox3d_authoring_object_destroy(clone_object);
    clone_object = NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, clone_entity, &clone_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(clone_render_mesh == clone_previous_mesh);
    henka_scene_destroy_entity(scene, clone_entity);
    sandbox3d_authoring_object_destroy(source_object);
    henka_mesh_destroy(clone_previous_mesh);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_model_primitive_bridge(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_entity entity;
    henka_mesh* previous_mesh = NULL;
    henka_mesh* authored_mesh = NULL;
    const henka_material_asset* material_asset =
        (const henka_material_asset*)(uintptr_t)3U;
    henka_bounds authored_bounds;
    henka_model_vertex vertices[4] = {0};
    uint32_t indices[6] = {0U, 1U, 2U, 0U, 2U, 3U};
    henka_model_scene_primitive primitive = {0};
    henka_authoring_mesh_counts counts;

    config.application_name = "Henka Imported Authoring Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Imported Showcase Primitive");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, entity, previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_material_asset(scene, entity, material_asset) == HENKA_SUCCESS);

    vertices[0].position = (henka_vec3){-1.0f, -1.0f, 0.0f};
    vertices[1].position = (henka_vec3){1.0f, -1.0f, 0.0f};
    vertices[2].position = (henka_vec3){1.0f, 1.0f, 0.0f};
    vertices[3].position = (henka_vec3){-1.0f, 1.0f, 0.0f};
    vertices[0].uv = (henka_vec2){0.0f, 0.0f};
    vertices[1].uv = (henka_vec2){1.0f, 0.0f};
    vertices[2].uv = (henka_vec2){1.0f, 1.0f};
    vertices[3].uv = (henka_vec2){0.0f, 1.0f};
    vertices[0].material_region = 2U;
    vertices[1].material_region = 2U;
    vertices[2].material_region = 2U;
    vertices[3].material_region = 4U;
    primitive.vertices = vertices;
    primitive.vertex_count = 4U;
    primitive.indices = indices;
    primitive.index_count = 6U;

    indices[5] = 4U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_model_primitive(
        engine, scene, entity, &primitive, 8U, &object) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(object == NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &authored_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(authored_mesh == previous_mesh);
    indices[5] = 3U;

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_model_primitive(
        engine, scene, entity, &primitive, 8U, &object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(object != NULL);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.faces == 2U && counts.edges == 5U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &authored_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(authored_mesh != NULL && authored_mesh != previous_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset(scene, entity, &material_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_asset == (const henka_material_asset*)(uintptr_t)3U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene, entity, &authored_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(authored_bounds.extents.x > 0.0f && authored_bounds.extents.y > 0.0f);

    {
        const henka_authoring_mesh_counts before_profile =
            henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        const henka_vec3 before_position =
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), 3U)->position;
        const sandbox3d_authoring_region_transform profile = {
            {-1.0f, -1.0f, -0.1f},
            {1.0f, 1.0f, 0.1f},
            {0.0f, 0.0f, 0.0f},
            {1.25f, 1.0f, 0.75f},
            {0.125f, 0.0f, 0.0f}};
        size_t affected_vertices = 0U;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_transform_vertex_region(
            object, &profile, &affected_vertices) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(affected_vertices == 4U);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object)).vertices == before_profile.vertices);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object)).faces == before_profile.faces);
        {
            const henka_authoring_mesh* profiled_mesh =
                sandbox3d_authoring_object_get_mesh(object);
            const henka_authoring_mesh_counts profiled_counts =
                henka_authoring_mesh_get_counts(profiled_mesh);
            const henka_authoring_mesh_desc profiled_desc =
                henka_authoring_mesh_get_desc(profiled_mesh);
            size_t active_vertices = 0U;
            size_t active_edges = 0U;
            size_t active_faces = 0U;
            size_t physical_slot;
            float minimum_x = 1000000.0f;
            float maximum_x = -1000000.0f;
            float minimum_y = 1000000.0f;
            float maximum_y = -1000000.0f;
            for (physical_slot = 0U; physical_slot < profiled_desc.max_vertices; ++physical_slot)
            {
                henka_authoring_vertex_id vertex_id = HENKA_AUTHORING_INVALID_ID;
                const henka_authoring_vertex* vertex;
                if (henka_authoring_mesh_get_vertex_id_at(
                        profiled_mesh, physical_slot, &vertex_id) != HENKA_SUCCESS)
                {
                    continue;
                }
                vertex = henka_authoring_mesh_get_vertex(profiled_mesh, vertex_id);
                if (vertex == NULL) continue;
                ++active_vertices;
                if (vertex->position.x < minimum_x) minimum_x = vertex->position.x;
                if (vertex->position.x > maximum_x) maximum_x = vertex->position.x;
                if (vertex->position.y < minimum_y) minimum_y = vertex->position.y;
                if (vertex->position.y > maximum_y) maximum_y = vertex->position.y;
            }
            for (physical_slot = 0U; physical_slot < profiled_desc.max_edges; ++physical_slot)
            {
                henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
                const henka_authoring_edge* edge;
                size_t face_index;
                if (henka_authoring_mesh_get_edge_id_at(
                        profiled_mesh, physical_slot, &edge_id) != HENKA_SUCCESS)
                {
                    continue;
                }
                edge = henka_authoring_mesh_get_edge(profiled_mesh, edge_id);
                if (edge == NULL) continue;
                ++active_edges;
                HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge_face_count(profiled_mesh, edge_id) >= 1U);
                HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge_face_count(profiled_mesh, edge_id) <= 2U);
                for (face_index = 0U; face_index < edge->face_count; ++face_index)
                {
                    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
                    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge_face_at(
                        profiled_mesh, edge_id, face_index, &face_id) == HENKA_SUCCESS);
                    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(profiled_mesh, face_id) != NULL);
                }
            }
            for (physical_slot = 0U; physical_slot < profiled_desc.max_faces; ++physical_slot)
            {
                henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
                if (henka_authoring_mesh_get_face_id_at(
                        profiled_mesh, physical_slot, &face_id) == HENKA_SUCCESS &&
                    henka_authoring_mesh_get_face(profiled_mesh, face_id) != NULL)
                {
                    ++active_faces;
                }
            }
            HENKA_TEST_ASSERT(active_vertices == profiled_counts.vertices);
            HENKA_TEST_ASSERT(active_edges == profiled_counts.edges);
            HENKA_TEST_ASSERT(active_faces == profiled_counts.faces);
            HENKA_TEST_ASSERT(maximum_x > minimum_x && maximum_y > minimum_y);
            HENKA_TEST_ASSERT(minimum_x < -0.9f && maximum_x > 0.9f);
            HENKA_TEST_ASSERT(minimum_y < -0.9f && maximum_y > 0.9f);
        }
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), 3U)->position.x,
            before_position.x * 1.25f + 0.125f,
            0.0001f);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), 3U)->position.x,
            before_position.x,
            0.0001f);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    }

    {
        const henka_authoring_mesh_counts before_regions =
            henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        const sandbox3d_authoring_region_transform regions[] = {
            {{-2.0f, -1.0f, -1.0f}, {2.0f, 0.0f, 1.0f}, {0.0f, -0.55f, 0.0f},
                {1.10f, 0.95f, 1.0f}, {0.10f, 0.0f, 0.0f}},
            {{-2.0f, 0.0f, -1.0f}, {2.0f, 1.0f, 1.0f}, {0.0f, 0.55f, 0.0f},
                {0.90f, 1.08f, 1.0f}, {-0.08f, 0.05f, 0.0f}}};
        size_t affected_regions = 0U;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_transform_vertex_regions(
            object, regions, sizeof(regions) / sizeof(regions[0]),
            &affected_regions) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(affected_regions == 4U);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object)).vertices == before_regions.vertices);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object)).faces == before_regions.faces);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object)).vertices == before_regions.vertices);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    }

    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_face(object, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bevel_selected_face(object, 0.1f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces > counts.faces);

    sandbox3d_authoring_object_destroy(object);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &authored_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(authored_mesh == previous_mesh);
    henka_scene_destroy(scene);
    henka_mesh_destroy(previous_mesh);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_real_gltf_import_bridge(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_model_scene_data imported_scene = {0};
    sandbox3d_authoring_object* object = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_mesh* previous_mesh = NULL;
    henka_mesh* authored_mesh = NULL;
    henka_mesh* render_after_reload = NULL;
    henka_bounds authored_bounds;
    henka_authoring_mesh_counts counts;
    henka_authoring_mesh_counts saved_counts;
    henka_authoring_mesh_counts changed_counts;
    henka_authoring_mesh_counts restored_counts;

    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf(
        "assets/models/henka_marker.gltf",
        &imported_scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(imported_scene.primitive_count >= 1U);
    HENKA_TEST_ASSERT(imported_scene.primitives[0].vertices != NULL);
    HENKA_TEST_ASSERT(imported_scene.primitives[0].indices != NULL);
    HENKA_TEST_ASSERT(imported_scene.primitives[0].vertex_count >= 3U);
    HENKA_TEST_ASSERT(imported_scene.primitives[0].index_count >= 3U);

    config.application_name = "Henka glTF Authoring Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Imported glTF Authoring Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, entity, previous_mesh) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_model_primitive(
        engine,
        scene,
        entity,
        &imported_scene.primitives[0],
        8U,
        &object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(object != NULL);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices >= 3U && counts.faces >= 1U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &authored_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(authored_mesh != NULL && authored_mesh != previous_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        scene, entity, &authored_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(authored_bounds.extents.x > 0.0f);
    HENKA_TEST_ASSERT(authored_bounds.extents.y > 0.0f);
    HENKA_TEST_ASSERT(authored_bounds.extents.z >= 0.0f);

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    saved_counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(
        object, "build/test_tmp/authoring_gltf_bridge.hams") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_extrude_selected_face(
        object, 0.125f) == HENKA_SUCCESS);
    changed_counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(changed_counts.faces > saved_counts.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(
        object, "build/test_tmp/authoring_gltf_bridge.hams") == HENKA_SUCCESS);
    restored_counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(restored_counts.vertices == saved_counts.vertices);
    HENKA_TEST_ASSERT(restored_counts.edges == saved_counts.edges);
    HENKA_TEST_ASSERT(restored_counts.faces == saved_counts.faces);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &render_after_reload) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_after_reload != NULL);

    sandbox3d_authoring_object_destroy(object);
    object = NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &authored_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(authored_mesh == previous_mesh);
    henka_scene_destroy(scene);
    scene = NULL;
    henka_mesh_destroy(previous_mesh);
    previous_mesh = NULL;
    henka_model_scene_data_destroy(&imported_scene);
    henka_engine_destroy(engine);
    engine = NULL;
}

static void henka_test_sandbox3d_object_authoring_real_obj_import_bridge(void)
{
    static const char* obj_source =
        "# production-loader authoring bridge\n"
        "v -1.0 -1.0 0.0\n"
        "v 1.0 -1.0 0.0\n"
        "v 1.0 1.0 0.0\n"
        "v -1.0 1.0 0.0\n"
        "vt 0.0 0.0\n"
        "vt 1.0 0.0\n"
        "vt 1.0 1.0\n"
        "vt 0.0 1.0\n"
        "f 1/1 2/2 3/3 4/4\n";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_model_data imported = {0};
    henka_obj_polygon_provenance provenance={0};
    henka_model_data ordinary={0};
    const size_t allocations_before=henka_memory_get_allocation_count();
    sandbox3d_authoring_object* object = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_mesh* previous_mesh = NULL;
    henka_mesh* current_mesh = NULL;
    henka_material material;
    henka_authoring_mesh_counts counts;
    henka_authoring_mesh_desc mesh_desc;
    size_t face_slot;
    size_t checked_faces = 0U;

    config.application_name = "Henka Real OBJ Authoring Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(
        obj_source,"authoring-bridge.obj",&ordinary)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory_with_provenance(
        obj_source,"authoring-bridge.obj",&imported,&provenance)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(provenance.polygon_count==1U && provenance.triangulated_polygon_count==0U);
    HENKA_TEST_ASSERT(provenance.polygons[0].first_index==0U && provenance.polygons[0].index_count==6U);
    HENKA_TEST_ASSERT(ordinary.vertex_count==imported.vertex_count && ordinary.index_count==imported.index_count);
    HENKA_TEST_ASSERT(!memcmp(ordinary.indices,imported.indices,imported.index_count*sizeof(*imported.indices)));
    for (size_t i=0;i<imported.vertex_count;++i)
    {
        HENKA_TEST_ASSERT(!memcmp(&ordinary.vertices[i].position,&imported.vertices[i].position,sizeof(henka_vec3)));
        HENKA_TEST_ASSERT(!memcmp(&ordinary.vertices[i].normal,&imported.vertices[i].normal,sizeof(henka_vec3)));
        HENKA_TEST_ASSERT(!memcmp(&ordinary.vertices[i].uv,&imported.vertices[i].uv,sizeof(henka_vec2)));
    }
    henka_model_data_destroy(&ordinary);
    /* Failure leaves both previously published results intact. */
    henka_model_vertex* original_vertices=imported.vertices;
    henka_obj_polygon_span* original_polygons=provenance.polygons;
    const size_t published_allocations=henka_memory_get_allocation_count();
    bool completed=false;
    size_t allocation_budget;
    /* Exhaust each allocation boundary for this small quad fixture, including
     * the optional span allocation, until the first successful replacement. */
    for (allocation_budget=0U;allocation_budget<128U;++allocation_budget)
    {
        henka_memory_test_fail_after(allocation_budget);
        const henka_result replacement=henka_model_data_load_obj_from_memory_with_provenance(
            obj_source,"authoring-bridge.obj",&imported,&provenance);
        henka_memory_test_disable_failures();
        if (replacement==HENKA_SUCCESS) {completed=true;break;}
        HENKA_TEST_ASSERT(imported.vertices==original_vertices &&
            provenance.polygons==original_polygons && provenance.polygon_count==1U);
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==published_allocations);
    }
    HENKA_TEST_ASSERT(completed && provenance.polygon_count==1U);
    printf("OBJ-PROVENANCE transactional allocation failures=%zu\n",allocation_budget);
    original_vertices=imported.vertices;
    original_polygons=provenance.polygons;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory_with_provenance(
        "v 0 0 0\nv 0 1 0\nv 1 0 0\nf 1 2 999\n","invalid.obj",&imported,&provenance)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(imported.vertices==original_vertices && provenance.polygons==original_polygons &&
        provenance.polygon_count==1U && henka_memory_get_allocation_count()==published_allocations);
    HENKA_TEST_ASSERT(imported.vertex_count == 6U);
    HENKA_TEST_ASSERT(imported.index_count == 6U);
    HENKA_TEST_ASSERT(imported.vertices != NULL && imported.indices != NULL);
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Imported OBJ Authoring Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, entity, previous_mesh) == HENKA_SUCCESS);
    material = henka_material_default();
    material.shader = (henka_shader*)(uintptr_t)1U;
    material.base_color = (henka_vec4){0.17f, 0.29f, 0.43f, 1.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene, entity, material) == HENKA_SUCCESS);

    henka_obj_polygon_span malformed={1U,6U};
    henka_obj_polygon_provenance invalid_spans={0};
    invalid_spans.polygons=&malformed;
    invalid_spans.polygon_count=1U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_model_data(engine,scene,entity,&imported,
        &invalid_spans,8U,&object)==HENKA_ERROR_INVALID_ARGUMENT && object==NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&current_mesh)==HENKA_SUCCESS && current_mesh==previous_mesh);
    /* Stale duplicate render UVs invalidate provenance and never replace
     * the previously installed scene mesh. */
    const uint32_t duplicate=imported.indices[5U];
    imported.vertices[duplicate].uv.x+=.25f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_model_data(
        engine,scene,entity,&imported,&provenance,8U,&object)!=HENKA_SUCCESS && object==NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,entity,&current_mesh)==HENKA_SUCCESS && current_mesh==previous_mesh);
    imported.vertices[duplicate].uv.x-=.25f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_model_data(
        engine,scene,entity,&imported,&provenance,8U,&object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(object != NULL);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &current_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(current_mesh != NULL && current_mesh != previous_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(scene, entity, &material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(material.base_color.x, 0.17f, 0.0001f);

    mesh_desc = henka_authoring_mesh_get_desc(sandbox3d_authoring_object_get_mesh(object));
    for (face_slot = 0U; face_slot < mesh_desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        size_t corner;

        if (henka_authoring_mesh_get_face_id_at(
                sandbox3d_authoring_object_get_mesh(object), face_slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), face_id);
        HENKA_TEST_ASSERT(face != NULL && face->corner_count == 4U);
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            henka_vec2 uv;
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_corner_uv(
                sandbox3d_authoring_object_get_mesh(object), face_id, corner, &uv) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(uv.x >= 0.0f && uv.x <= 1.0f && uv.y >= 0.0f && uv.y <= 1.0f);
        }
        ++checked_faces;
    }
    HENKA_TEST_ASSERT(checked_faces == 1U);
    const henka_authoring_mesh* native=sandbox3d_authoring_object_get_mesh(object);
    henka_authoring_render_vertex rendered_vertices[4];
    uint32_t rendered_indices[6];
    henka_authoring_render_data rendered={0};
    rendered.vertices=rendered_vertices;rendered.vertex_capacity=4U;
    rendered.indices=rendered_indices;rendered.index_capacity=6U;
    HENKA_TEST_ASSERT(henka_authoring_mesh_evaluate(native,&rendered)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(rendered.vertex_count==4U && rendered.index_count==imported.index_count);
    /* Same triangles and UVs, allowing only cyclic rotation (not reversed
     * winding or a new diagonal). Both halves select the one native face. */
    for (size_t t=0U;t<2U;++t)
    {
        bool found=false;
        for (size_t shift=0U;shift<3U;++shift)
        {
            bool equal=true;
            for (size_t i=0U;i<3U;++i)
            {
                const henka_model_vertex* expected=&imported.vertices[imported.indices[t*3U+i]];
                const henka_authoring_render_vertex* actual=&rendered.vertices[rendered.indices[t*3U+(i+shift)%3U]];
                equal=equal && !memcmp(&expected->position,&actual->position,sizeof(henka_vec3)) &&
                    !memcmp(&expected->uv,&actual->uv,sizeof(henka_vec2));
            }
            if (equal) found=true;
        }
        HENKA_TEST_ASSERT(found);
    }
    uint32_t left,right;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_find_component(object,(henka_ray){{-.75f,-.75f,1},{0,0,-1}},10,&left)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_find_component(object,(henka_ray){{.75f,.75f,1},{0,0,-1}},10,&right)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(left==right);
    henka_obj_polygon_provenance_destroy(&provenance);
    henka_model_data_destroy(&imported);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &current_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(current_mesh != NULL && current_mesh != previous_mesh);
    sandbox3d_authoring_object_destroy(object);
    object = NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &current_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(current_mesh == previous_mesh);
    henka_mesh_destroy(previous_mesh);
    henka_scene_destroy_entity(scene, entity);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations_before);
}


static void henka_test_sandbox3d_obj_polygon_fallback_and_file(void)
{
    /* Convex 9-corner polygon with negative indices; flat concave five-corner,
     * warped quad, and two intentionally distinct triangles. */
    static const char* text=
        "v 1 0 0\nv .8 .6 0\nv .2 1 0\nv -.5 .9 0\nv -1 .3 0\n"
        "v -.9 -.4 0\nv -.3 -.95 0\nv .4 -.9 0\nv .9 -.4 0\nf -1 -2 -3 -4 -5 -6 -7 -8 -9\n"
        "v 3 0 0\nv 5 0 0\nv 5 2 0\nv 4 1 0\nv 3 2 0\nf 10 11 12 13 14\n"
        "v 7 0 0\nv 9 0 0\nv 9 2 .5\nv 7 2 0\nf 15 16 17 18\n"
        "v 11 0 0\nv 13 0 0\nv 13 2 0\nv 11 2 0\nf 19 20 21\nf 19 21 22\n";
    const size_t allocations_before=henka_memory_get_allocation_count();
    henka_model_data model={0};
    henka_obj_polygon_provenance provenance={0};
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    sandbox3d_authoring_object* object=NULL;
    henka_entity entity;
    size_t corners;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory_with_provenance(text,"mixed.obj",&model,&provenance)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(provenance.polygon_count==1U && provenance.triangulated_polygon_count==2U);
    HENKA_TEST_ASSERT(henka_obj_polygon_corner_indices(&model,provenance.polygons[0],NULL,0,&corners)==HENKA_SUCCESS && corners==9U);
    /* Native file path exercises the parser and ownership cleanup instead of
     * merely constructing a test-only model primitive manually. */
    char path[160];
    FILE* output = henka_test_reserve_authoring_fixture(
        "build/test_tmp/henka-obj-native-provenance", "obj", path, sizeof(path));
    HENKA_TEST_ASSERT(output!=NULL);
    const size_t written=fwrite(text,1U,strlen(text),output);
    const int close_result=fclose(output);
    HENKA_TEST_ASSERT(written==strlen(text) && close_result==0);
    config.application_name="Henka OBJ native polygon import";
    config.window_width=320;config.window_height=240;config.enable_vsync=false;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    entity=henka_scene_create_entity_named(scene,"Native OBJ polygon file");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_obj(engine,scene,entity,path,8U,&object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(remove(path)==0);
    const henka_authoring_mesh* native=sandbox3d_authoring_object_get_mesh(object);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(native);
    HENKA_TEST_ASSERT(counts.vertices==22U && counts.faces==8U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_desc(native).max_face_corners>=9U);
    henka_authoring_render_vertex render_vertices[64];
    uint32_t render_indices[64];
    henka_authoring_render_data render={0};
    render.vertices=render_vertices;render.vertex_capacity=64U;
    render.indices=render_indices;render.index_capacity=64U;
    HENKA_TEST_ASSERT(henka_authoring_mesh_evaluate(native,&render)==HENKA_SUCCESS &&
        render.index_count==model.index_count);
    for (size_t t=0;t<model.index_count/3U;++t)
    {
        bool found=false;
        for (size_t shift=0;shift<3U;++shift)
        {
            bool equal=true;
            for (size_t i=0;i<3U;++i)
            {
                const henka_model_vertex* expected=&model.vertices[model.indices[t*3U+i]];
                const henka_authoring_render_vertex* actual=&render.vertices[render.indices[t*3U+(i+shift)%3U]];
                equal=equal && !memcmp(&expected->position,&actual->position,sizeof(henka_vec3)) &&
                    !memcmp(&expected->uv,&actual->uv,sizeof(henka_vec2));
            }
            if (equal) found=true;
        }
        HENKA_TEST_ASSERT(found);
    }
    char native_path[160];
    FILE* reservation = henka_test_reserve_authoring_fixture(
        "build/test_tmp/henka-obj-native-provenance", "hams", native_path, sizeof(native_path));
    HENKA_TEST_ASSERT(reservation!=NULL && fclose(reservation)==0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(object,native_path)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(object,native_path)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==8U);
    HENKA_TEST_ASSERT(remove(native_path)==0);
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    henka_obj_polygon_provenance_destroy(&provenance);
    henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations_before);
}

static void henka_test_sandbox3d_object_authoring_preserves_close_import_vertices(void)
{
    henka_engine_config config = {0};
    config.application_name = "Import distinct close-feature regression";
    config.window_width = 320;
    config.window_height = 240;
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_model_vertex vertices[3] = {0};
    uint32_t indices[3] = {0U, 1U, 2U};
    henka_model_scene_primitive primitive = {0};
    /* Distinct valid corners must not be welded by a distance tolerance
     * during the implicit Make Editable conversion. */
    vertices[0].position = (henka_vec3){0.0f, 0.0f, 0.0f};
    vertices[1].position = (henka_vec3){0.00004f, 0.0f, 0.0f};
    vertices[2].position = (henka_vec3){0.0f, 1.0f, 0.0f};
    primitive.vertices = vertices;
    primitive.vertex_count = 3U;
    primitive.indices = indices;
    primitive.index_count = 3U;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    const henka_entity entity = henka_scene_create_entity_named(scene, "Thin imported feature");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_model_primitive(
        engine, scene, entity, &primitive, 8U, &object) == HENKA_SUCCESS);
    const henka_authoring_mesh* mesh = sandbox3d_authoring_object_get_mesh(object);
    const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(mesh);
    HENKA_TEST_ASSERT(counts.vertices == 3U && counts.edges == 3U && counts.faces == 1U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(mesh));
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy_entity(scene, entity);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_rejects_unquantizable_position(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_model_vertex vertices[3] = {0};
    uint32_t indices[3] = {0U, 1U, 2U};
    henka_model_scene_primitive primitive = {0};
    sandbox3d_authoring_object* object = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_mesh* previous_mesh = NULL;
    henka_mesh* current_mesh = NULL;

    config.application_name = "Henka Imported Position Bounds Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    vertices[0].position = (henka_vec3){0.0f, 0.0f, 0.0f};
    vertices[1].position = (henka_vec3){1.0e30f, 0.0f, 0.0f};
    vertices[2].position = (henka_vec3){0.0f, 1.0f, 0.0f};
    primitive.vertices = vertices;
    primitive.vertex_count = 3U;
    primitive.indices = indices;
    primitive.index_count = 3U;

    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Imported Position Bounds Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, entity, previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_model_primitive(
        engine, scene, entity, &primitive, 8U, &object) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(object == NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &current_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(current_mesh == previous_mesh);
    henka_mesh_destroy(previous_mesh);
    henka_scene_destroy_entity(scene, entity);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_component_selection(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_mesh* previous_mesh = NULL;
    henka_entity entity;
    uint32_t id;

    config.application_name = "Henka Authoring Components Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Component Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, entity, previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) == HENKA_SUCCESS);

    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_extreme_face_band(
        object, (henka_vec3){0.0f, 1.0f, 0.0f}, true, 0.1f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_extreme_face_band(
        object, (henka_vec3){0.0f, 1.0f, 0.0f}, true, 0.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_extreme_face(
        object, (henka_vec3){0.0f, 1.0f, 0.0f}, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_extreme_face(
        object, (henka_vec3){0.0f, 1.0f, 0.0f}, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) != HENKA_AUTHORING_INVALID_ID);
    {
        sandbox3d_authoring_selection_query query = {0};
        query.kind = SANDBOX3D_AUTHORING_SELECTION_QUERY_FACE_SIDE_COUNT;
        query.face_side_count = 4U;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_matching_components(
            object, &query) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 6U);

        query.kind = SANDBOX3D_AUTHORING_SELECTION_QUERY_MATERIAL_REGION;
        query.material_region = 0U;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_matching_components(
            object, &query) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 6U);

        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, 1U, false) == HENKA_SUCCESS);
        query.kind = SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_MATERIAL_REGION;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_matching_components(
            object, &query) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 6U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 1U);

        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, 1U, false) == HENKA_SUCCESS);
        query.kind = SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_NORMAL;
        query.minimum_normal_dot = 0.99f;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_matching_components(
            object, &query) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 1U);

        query.face_side_count = 2U;
        query.kind = SANDBOX3D_AUTHORING_SELECTION_QUERY_FACE_SIDE_COUNT;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_matching_components(
            object, &query) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 1U);
    }

    {
        henka_ui_context* ui = NULL;
        henka_ui_frame_desc frame = {0};
        sandbox3d_modeling_selection_command_result command = {0};
        const henka_ui_rect bounds = {20.0f, 20.0f, 300.0f, 24.0f};

        HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
        henka_ui_set_visible(ui, true);
        frame.framebuffer_width = 640;
        frame.framebuffer_height = 480;
        frame.mouse_position = (henka_vec2){40.0f, 30.0f};
        frame.mouse_left_down = true;
        frame.mouse_left_pressed = true;
        HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
        sandbox3d_modeling_selection_commands_draw(
            ui, bounds, object, &command);
        HENKA_TEST_ASSERT(!command.invoked);
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

        frame.mouse_left_down = false;
        frame.mouse_left_pressed = false;
        frame.mouse_left_released = true;
        HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
        sandbox3d_modeling_selection_commands_draw(
            ui, bounds, object, &command);
        HENKA_TEST_ASSERT(command.invoked);
        HENKA_TEST_ASSERT(command.result == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            command.kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_FACE_SIDE_COUNT);
        HENKA_TEST_ASSERT(command.selected_count == 6U);
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
        henka_ui_destroy(ui);
    }

    {
        henka_authoring_mesh* plane_mesh = NULL;
        sandbox3d_authoring_object* plane_object = NULL;
        sandbox3d_authoring_selection_query query = {0};
        const henka_authoring_mesh_desc plane_desc =
            henka_authoring_mesh_desc_default();
        henka_authoring_edge_id hard_edge = HENKA_AUTHORING_INVALID_ID;
        const henka_entity plane_entity =
            henka_scene_create_entity_named(scene, "Topology Selection Plane");

        HENKA_TEST_ASSERT(plane_entity != HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
            &plane_desc, 1.0f, 1.0f, &plane_mesh) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge_id_at(
            plane_mesh, 0U, &hard_edge) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_hard(
            plane_mesh, hard_edge, true) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
            engine, scene, plane_entity, plane_mesh, 8U, &plane_object) == HENKA_SUCCESS);

        sandbox3d_authoring_object_set_selection_mode(
            plane_object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
        query.kind = SANDBOX3D_AUTHORING_SELECTION_QUERY_BOUNDARY;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_matching_components(
            plane_object, &query) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(
            plane_object) == 4U);

        query.kind = SANDBOX3D_AUTHORING_SELECTION_QUERY_HARD_EDGE;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_matching_components(
            plane_object, &query) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(
            plane_object) == 1U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(
            plane_object) == hard_edge);

        sandbox3d_authoring_object_set_selection_mode(
            plane_object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            plane_object, 1U, false) == HENKA_SUCCESS);
        query.kind = SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_MATERIAL_REGION;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_matching_components(
            plane_object, &query) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(
            plane_object) == 4U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(
            plane_object) == 1U);

        sandbox3d_authoring_object_destroy(plane_object);
        henka_authoring_mesh_destroy(plane_mesh);
    }

    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_all_components(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 8U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_invert_component_selection(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_none_components(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 2U, true) == HENKA_SUCCESS);
    {
        const uint32_t replacement[] = {3U, 5U, 7U};
        const uint32_t invalid_replacement[] = {3U, 99U};
        const uint32_t unsorted_replacement[] = {5U, 3U};
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_replace_component_selection(
            object, replacement, 3U, 5U) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 3U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 5U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_replace_component_selection(
            object, invalid_replacement, 2U, 3U) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 3U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 5U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_replace_component_selection(
            object, unsorted_replacement, 2U, 3U) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 3U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 5U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_shrink_component_selection(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 2U, true) == HENKA_SUCCESS);
    {
        const henka_authoring_mesh* before_mesh = sandbox3d_authoring_object_get_mesh(object);
        const henka_authoring_vertex* before_first = henka_authoring_mesh_get_vertex(before_mesh, 1U);
        const henka_authoring_vertex* before_second = henka_authoring_mesh_get_vertex(before_mesh, 2U);
        henka_vec3 pivot;
        henka_quat rotation;
        henka_vec3 expected_first;
        henka_vec3 expected_second;
        HENKA_TEST_ASSERT(before_first != NULL && before_second != NULL);
        pivot = henka_vec3_scale(
            henka_vec3_add(before_first->position, before_second->position), 0.5f);
        rotation = henka_quat_from_axis_angle(
            (henka_vec3){0.0f, 1.0f, 0.0f}, 1.57079632679f);
        expected_first = henka_vec3_add(
            pivot,
            henka_quat_rotate_vec3(
                rotation,
                henka_vec3_subtract(before_first->position, pivot)));
        expected_second = henka_vec3_add(
            pivot,
            henka_quat_rotate_vec3(
                rotation,
                henka_vec3_subtract(before_second->position, pivot)));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_rotate_selected_components(
            object,
            (henka_vec3){0.0f, 1.0f, 0.0f},
            1.57079632679f,
            SANDBOX3D_AUTHORING_PIVOT_MEDIAN,
            SANDBOX3D_AUTHORING_ORIENTATION_LOCAL) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
            expected_first.x,
            0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), 2U)->position.z,
            expected_second.z,
            0.0001f);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_rotate_selected_components(
            object,
            (henka_vec3){0.0f, 0.0f, 0.0f},
            1.0f,
            SANDBOX3D_AUTHORING_PIVOT_MEDIAN,
            SANDBOX3D_AUTHORING_ORIENTATION_LOCAL) != HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    {
        const henka_authoring_mesh* mesh = sandbox3d_authoring_object_get_mesh(object);
        const henka_authoring_vertex* selected_before = henka_authoring_mesh_get_vertex(mesh, 1U);
        henka_vec3 selected_before_position;
        henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_edge* edge;
        henka_authoring_vertex_id neighbor_id;
        const henka_authoring_vertex* neighbor_before;
        henka_vec3 neighbor_before_position;
        const henka_authoring_vertex* selected_after;
        const henka_authoring_vertex* neighbor_after;
        float selected_delta;
        float neighbor_delta;
        HENKA_TEST_ASSERT(selected_before != NULL);
        selected_before_position = selected_before->position;
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_edge_at(
            mesh, 1U, 0U, &edge_id) == HENKA_SUCCESS);
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        HENKA_TEST_ASSERT(edge != NULL);
        neighbor_id = edge->vertices[0] == 1U ? edge->vertices[1] : edge->vertices[0];
        neighbor_before = henka_authoring_mesh_get_vertex(mesh, neighbor_id);
        HENKA_TEST_ASSERT(neighbor_before != NULL);
        neighbor_before_position = neighbor_before->position;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_proportional_move_selected_components(
            object, (henka_vec3){0.0f, 0.4f, 0.0f}, 1U) == HENKA_SUCCESS);
        selected_after = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U);
        neighbor_after = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), neighbor_id);
        HENKA_TEST_ASSERT(selected_after != NULL && neighbor_after != NULL);
        selected_delta = selected_after->position.y - selected_before_position.y;
        neighbor_delta = neighbor_after->position.y - neighbor_before_position.y;
        HENKA_TEST_ASSERT(selected_delta > 0.39f && selected_delta < 0.41f);
        HENKA_TEST_ASSERT(neighbor_delta > 0.19f && neighbor_delta < 0.21f);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 2U, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(object, 1U, &id) == HENKA_SUCCESS && id == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_selected_components(
        object, (henka_vec3){0.25f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_grow_component_selection(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) > 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_connected_components(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 8U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_scale_selected_components(
        object, (henka_vec3){1.05f, 1.0f, 1.05f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_edge_loop(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) >= 1U);
    HENKA_TEST_ASSERT(henka_test_selected_edge_contains(object, 1U));
    {
        size_t selected_index;
        for (selected_index = 0U;
             selected_index < sandbox3d_authoring_object_get_selected_component_count(object);
             ++selected_index)
        {
            uint32_t selected_edge_id = HENKA_AUTHORING_INVALID_ID;
            const henka_authoring_edge* selected_edge;
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
                object, selected_index, &selected_edge_id) == HENKA_SUCCESS);
            selected_edge = henka_authoring_mesh_get_edge(
                sandbox3d_authoring_object_get_mesh(object), selected_edge_id);
            HENKA_TEST_ASSERT(selected_edge != NULL);
            HENKA_TEST_ASSERT(selected_edge->face_count >= 1U);
        }
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_edge_ring(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) > 1U);
    {
        size_t selected_index;
        for (selected_index = 0U;
             selected_index < sandbox3d_authoring_object_get_selected_component_count(object);
             ++selected_index)
        {
            uint32_t selected_edge_id = HENKA_AUTHORING_INVALID_ID;
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
                object, selected_index, &selected_edge_id) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
                sandbox3d_authoring_object_get_mesh(object), selected_edge_id) != NULL);
        }
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_grow_component_selection(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) >= 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_connected_components(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 12U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_scale_selected_components(
        object, (henka_vec3){1.0f, 1.05f, 1.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_selected_components(
        object, (henka_vec3){0.0f, 0.25f, 0.0f}) == HENKA_SUCCESS);

    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == 1U);
    {
        const henka_authoring_mesh* before_mesh = sandbox3d_authoring_object_get_mesh(object);
        const henka_authoring_face* before_face = henka_authoring_mesh_get_face(before_mesh, 1U);
        const henka_authoring_vertex* before_first;
        const henka_authoring_vertex* before_second;
        const henka_authoring_vertex* before_third;
        henka_vec3 before_normal;
        henka_vec3 before_position;
        henka_authoring_vertex_id first_vertex_id;
        const henka_authoring_vertex* after_vertex;
        HENKA_TEST_ASSERT(before_face != NULL && before_face->corner_count >= 3U);
        first_vertex_id = before_face->vertices[0];
        before_first = henka_authoring_mesh_get_vertex(before_mesh, before_face->vertices[0]);
        before_second = henka_authoring_mesh_get_vertex(before_mesh, before_face->vertices[1]);
        before_third = henka_authoring_mesh_get_vertex(before_mesh, before_face->vertices[2]);
        HENKA_TEST_ASSERT(before_first != NULL && before_second != NULL && before_third != NULL);
        before_position = before_first->position;
        before_normal = henka_vec3_normalize(henka_vec3_cross(
            henka_vec3_subtract(before_second->position, before_first->position),
            henka_vec3_subtract(before_third->position, before_first->position)));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_selected_face_normal(object, 0.25f) == HENKA_SUCCESS);
        after_vertex = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), first_vertex_id);
        HENKA_TEST_ASSERT(after_vertex != NULL);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            after_vertex->position.x,
            before_position.x + before_normal.x * 0.25f,
            0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            after_vertex->position.y,
            before_position.y + before_normal.y * 0.25f,
            0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            after_vertex->position.z,
            before_position.z + before_normal.z * 0.25f,
            0.0001f);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    }
    {
        const henka_authoring_mesh* mesh = sandbox3d_authoring_object_get_mesh(object);
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, 1U);
        henka_authoring_vertex_id ordered[HENKA_AUTHORING_MESH_HARD_MAX_FACE_CORNERS];
        size_t ordered_count = 0U;
        size_t corner;
        HENKA_TEST_ASSERT(face != NULL);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_face_ordered_corners(
            object,
            1U,
            ordered,
            sizeof(ordered) / sizeof(ordered[0]),
            &ordered_count) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(ordered_count == face->corner_count);
        for (corner = 0U; corner < ordered_count; ++corner)
        {
            HENKA_TEST_ASSERT(ordered[corner] == face->vertices[corner]);
            HENKA_TEST_ASSERT(ordered[(corner + 1U) % ordered_count] != ordered[corner]);
        }
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_face_ordered_corners(
            object,
            1U,
            ordered,
            2U,
            &ordered_count) != HENKA_SUCCESS);
        HENKA_TEST_ASSERT(ordered_count == 0U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_grow_component_selection(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) >= 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_connected_components(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 6U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_scale_selected_components(
        object, (henka_vec3){1.02f, 1.02f, 1.02f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_face(object, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_scale_selected_components_with_pivot(
        object,
        (henka_vec3){1.01f, 1.01f, 1.01f},
        SANDBOX3D_AUTHORING_PIVOT_ACTIVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_rotate_selected_components(
        object,
        (henka_vec3){0.0f, 1.0f, 0.0f},
        0.1f,
        SANDBOX3D_AUTHORING_PIVOT_ACTIVE,
        SANDBOX3D_AUTHORING_ORIENTATION_NORMAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_rotate_selected_components(
        object,
        (henka_vec3){0.0f, 1.0f, 0.0f},
        0.1f,
        SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL,
        SANDBOX3D_AUTHORING_ORIENTATION_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    {
        const henka_authoring_mesh_counts before_delete = henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_face(object, 1U) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_delete_selected_faces(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object)).faces < before_delete.faces);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object)).faces == before_delete.faces);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), 1U) != NULL);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_face(object, 1U) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_connected_components(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_delete_selected_faces(object) != HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object)).faces == before_delete.faces);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    }
    sandbox3d_authoring_object_destroy(object);
    henka_mesh_destroy(previous_mesh);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_hover_query_preserves_selection(void)
{
    static const sandbox3d_authoring_selection_mode modes[] = {
        SANDBOX3D_AUTHORING_SELECTION_FACE,
        SANDBOX3D_AUTHORING_SELECTION_VERTEX,
        SANDBOX3D_AUTHORING_SELECTION_EDGE};
    static const henka_ray hit_rays[] = {
        {{0.0f, 0.0f, 3.0f}, {0.0f, 0.0f, -1.0f}},
        {{0.5f, 0.5f, 3.0f}, {0.0f, 0.0f, -1.0f}},
        {{0.5f, 0.0f, 3.0f}, {0.0f, 0.0f, -1.0f}}};
    const henka_ray miss_ray = {
        {4.0f, 4.0f, 3.0f},
        {0.0f, 0.0f, -1.0f}};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_mesh* previous_mesh = NULL;
    henka_entity entity;
    size_t mode_index;

    config.application_name = "Henka Authoring Hover Query Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Hover Query Source");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, entity, previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) == HENKA_SUCCESS);

    for (mode_index = 0U; mode_index < sizeof(modes) / sizeof(modes[0]); ++mode_index)
    {
        uint32_t hovered_id = HENKA_AUTHORING_INVALID_ID;
        uint32_t active_before;
        henka_authoring_face_id selected_face_before;
        size_t selected_count_before;
        const henka_authoring_mesh* mesh;

        sandbox3d_authoring_object_set_selection_mode(object, modes[mode_index]);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
        active_before = sandbox3d_authoring_object_get_active_component_id(object);
        selected_face_before = sandbox3d_authoring_object_get_selected_face(object);
        selected_count_before = sandbox3d_authoring_object_get_selected_component_count(object);

        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_find_component(
                object,
                hit_rays[mode_index],
                100.0f,
                &hovered_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hovered_id != HENKA_AUTHORING_INVALID_ID);
        mesh = sandbox3d_authoring_object_get_mesh(object);
        HENKA_TEST_ASSERT(mesh != NULL);
        if (modes[mode_index] == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(mesh, hovered_id) != NULL);
        }
        else if (modes[mode_index] == SANDBOX3D_AUTHORING_SELECTION_EDGE)
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(mesh, hovered_id) != NULL);
        }
        else
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(mesh, hovered_id) != NULL);
        }
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_selected_component_count(object) ==
            selected_count_before);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_active_component_id(object) == active_before);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_selected_face(object) == selected_face_before);

        hovered_id = 17U;
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_find_component(
                object,
                miss_ray,
                100.0f,
                &hovered_id) != HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hovered_id == HENKA_AUTHORING_INVALID_ID);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_selected_component_count(object) ==
            selected_count_before);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_active_component_id(object) == active_before);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_selected_face(object) == selected_face_before);

        HENKA_TEST_ASSERT(sandbox3d_authoring_object_pick_component(
            object, hit_rays[mode_index], 100.0f, false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) !=
            HENKA_AUTHORING_INVALID_ID);
    }

    sandbox3d_authoring_object_destroy(object);
    henka_mesh_destroy(previous_mesh);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_ring_exact_grid(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh_desc desc = {16U, 32U, 16U, 4U};
    henka_authoring_vertex_id vertices[8];
    henka_authoring_edge_id expected_edges[4];
    henka_entity entity;
    size_t column;

    config.application_name = "Henka Edge Ring Exact Grid Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Edge Ring Grid");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 3U, 1U, vertices, 8U) == HENKA_SUCCESS);
    for (column = 0U; column < 4U; ++column)
    {
        HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
            source, vertices[column], vertices[column + 4U], &expected_edges[column]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, expected_edges[1], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_edge_ring(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_edge_set_matches(source, object, expected_edges, 4U));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == expected_edges[1]);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_edge_loop(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(henka_test_selected_edge_contains(object, expected_edges[1]));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_loop_exact_grid(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh_desc desc = {16U, 32U, 16U, 4U};
    henka_authoring_vertex_id vertices[12];
    henka_authoring_edge_id expected_edges[3];
    henka_entity entity;
    size_t row;
    size_t column;
    henka_authoring_edge_id edge_id;

    config.application_name = "Henka Edge Loop Exact Grid Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Edge Loop Grid");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 3U, vertices, 12U) == HENKA_SUCCESS);
    for (row = 0U; row < 3U; ++row)
    {
        HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
            source,
            vertices[1U + row * 3U],
            vertices[1U + (row + 1U) * 3U],
            &expected_edges[row]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, expected_edges[1], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_edge_loop(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_edge_set_matches(source, object, expected_edges, 3U));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == expected_edges[1]);
    HENKA_TEST_ASSERT(henka_test_edges_share_vertex(source, expected_edges[0], expected_edges[1]));
    HENKA_TEST_ASSERT(henka_test_edges_share_vertex(source, expected_edges[1], expected_edges[2]));
    for (row = 0U; row < 3U; ++row)
    {
        for (column = 0U; column <= 2U; column += 2U)
        {
            HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
                source,
                vertices[column + row * 3U],
                vertices[column + (row + 1U) * 3U],
                &edge_id) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(!henka_test_selected_edge_contains(object, edge_id));
        }
    }
    for (row = 0U; row < 4U; ++row)
    {
        for (column = 0U; column < 2U; ++column)
        {
            HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
                source,
                vertices[column + row * 3U],
                vertices[column + 1U + row * 3U],
                &edge_id) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(!henka_test_selected_edge_contains(object, edge_id));
        }
    }

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_bridge(void)
{
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f},
        {3.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_edge_id bridge_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id face_id;
    henka_entity entity;
    size_t index;
    henka_authoring_mesh_counts counts;

    config.application_name = "Henka Boundary Edge Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Edge Bridge");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.125f * (float)index, 0.5f}, 6U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 2U; ++index)
    {
        const henka_authoring_face* face;
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face_vertices[index], 4U, 6U, true, &face_id) == HENKA_SUCCESS);
        face = henka_authoring_mesh_get_face(source, face_id);
        HENKA_TEST_ASSERT(face != NULL && face->corner_count == 4U);
        bridge_edges[index] = index == 0U ? face->edges[1] : face->edges[3];
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, bridge_edges[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, bridge_edges[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bridge_selected_boundary_edges(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 8U && counts.faces == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_boundary_edge_pair_batch_bridge(void)
{
    const henka_vec3 positions[16] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f},
        {0.0f, 3.0f, 0.0f}, {1.0f, 3.0f, 0.0f}, {1.0f, 4.0f, 0.0f}, {0.0f, 4.0f, 0.0f},
        {3.0f, 3.0f, 0.0f}, {4.0f, 3.0f, 0.0f}, {4.0f, 4.0f, 0.0f}, {3.0f, 4.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[4][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U},
        {9U, 10U, 11U, 12U}, {13U, 14U, 15U, 16U}};
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_edge_id bridge_edges[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    sandbox3d_modeling_operator_session operator_session = {0};
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Boundary Edge Pair Batch Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Edge Pair Batch Bridge");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 16U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.0625f * (float)index, 0.5f}, 6U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 4U; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face_vertices[index], 4U, 6U, true, &face_id) == HENKA_SUCCESS);
        face = henka_authoring_mesh_get_face(source, face_id);
        HENKA_TEST_ASSERT(face != NULL && face->corner_count == 4U);
        bridge_edges[index] = face->edges[1];
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 16U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    for (index = 0U; index < 4U; ++index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, bridge_edges[index], index != 0U) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 4U);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bridge_selected_boundary_edges(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges + 4U && after.faces == before.faces + 2U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 4U);
    for (index = 0U; index < 4U; ++index)
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_edge* selected_edge;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, index, &selected_id) == HENKA_SUCCESS);
        selected_edge = henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object),
            (henka_authoring_edge_id)selected_id);
        HENKA_TEST_ASSERT(selected_edge != NULL && selected_edge->face_count == 1U);
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object,
        SANDBOX3D_MODELING_OPERATOR_EDGE_BRIDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &operator_session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&operator_session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object,
        SANDBOX3D_MODELING_OPERATOR_EDGE_BRIDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &operator_session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&operator_session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == after.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    sandbox3d_modeling_operator_reset(&operator_session);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_chain_bridge(void)
{
    enum { EDGE_COUNT = 33U, VERTEX_COUNT = EDGE_COUNT + 1U };
    const henka_authoring_mesh_desc desc = {136U, 512U, 128U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id lower[2][VERTEX_COUNT];
    henka_authoring_vertex_id upper[2][VERTEX_COUNT];
    henka_authoring_edge_id chain_edges[2][EDGE_COUNT];
    henka_authoring_face_id face_id;
    henka_entity entity;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts counts;
    sandbox3d_modeling_operator_session operator_session = {0};
    size_t strip;
    size_t index;

    config.application_name = "Henka Boundary Edge Chain Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Edge Chain Bridge");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (strip = 0U; strip < 2U; ++strip)
    {
        const float y = strip == 0U ? 0.0f : 3.0f;
        for (index = 0U; index < VERTEX_COUNT; ++index)
        {
            const float x = (float)index;
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
                source,
                (henka_vec3){x, y, 0.0f},
                (henka_vec2){x, 0.0f},
                6U,
                &lower[strip][index]) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
                source,
                (henka_vec3){x, y, 1.0f},
                (henka_vec2){x, 1.0f},
                6U,
                &upper[strip][index]) == HENKA_SUCCESS);
        }
        for (index = 0U; index < EDGE_COUNT; ++index)
        {
            const henka_authoring_vertex_id face_vertices[4] = {
                lower[strip][index],
                lower[strip][index + 1U],
                upper[strip][index + 1U],
                upper[strip][index]};
            const henka_authoring_face* face;
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
                source, face_vertices, 4U, 6U, true, &face_id) == HENKA_SUCCESS);
            face = henka_authoring_mesh_get_face(source, face_id);
            HENKA_TEST_ASSERT(face != NULL && face->corner_count == 4U);
            chain_edges[strip][index] = face->edges[0];
        }
    }
    before = henka_authoring_mesh_get_counts(source);
    HENKA_TEST_ASSERT(before.vertices == 136U && before.faces == 66U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    for (strip = 0U; strip < 2U; ++strip)
    {
        for (index = 0U; index < EDGE_COUNT; ++index)
        {
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
                object,
                chain_edges[strip][index],
                strip != 0U || index != 0U) == HENKA_SUCCESS);
        }
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) ==
        2U * EDGE_COUNT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bridge_selected_boundary_edges(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices &&
        counts.edges == before.edges + EDGE_COUNT + 1U &&
        counts.faces == before.faces + EDGE_COUNT);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices && counts.edges == before.edges &&
        counts.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices && counts.edges == before.edges &&
        counts.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object,
        SANDBOX3D_MODELING_OPERATOR_EDGE_BRIDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &operator_session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices && counts.edges == before.edges &&
        counts.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&operator_session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object,
        SANDBOX3D_MODELING_OPERATOR_EDGE_BRIDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &operator_session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&operator_session) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices &&
        counts.edges == before.edges + EDGE_COUNT + 1U &&
        counts.faces == before.faces + EDGE_COUNT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    sandbox3d_modeling_operator_reset(&operator_session);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_closed_boundary_loop_bridge(void)
{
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
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_edge_id loop_edges[2][4] = {
        {HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
         HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID},
        {HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
         HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID}};
    henka_entity entity;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    sandbox3d_modeling_operator_session operator_session = {0};
    size_t index;
    size_t loop_index;

    config.application_name = "Henka Closed Boundary Loop Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Closed Boundary Loop Bridge");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 16U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.125f * (float)index, 0.5f}, 6U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 10U; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face_vertices[index], 4U, 6U, true, &face_id) == HENKA_SUCCESS);
    }
    for (index = 0U; index < desc.max_edges; ++index)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(source, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(source, edge_id);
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
            HENKA_TEST_ASSERT(loop_edges[loop_index][index] != HENKA_AUTHORING_INVALID_ID);
        }
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 16U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    for (loop_index = 0U; loop_index < 2U; ++loop_index)
    {
        for (index = 0U; index < 4U; ++index)
        {
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
                object, loop_edges[loop_index][index],
                loop_index != 0U || index != 0U) == HENKA_SUCCESS);
        }
    }
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bridge_selected_boundary_edges(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges + 4U && after.faces == before.faces + 4U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object,
        SANDBOX3D_MODELING_OPERATOR_EDGE_BRIDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &operator_session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&operator_session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object,
        SANDBOX3D_MODELING_OPERATOR_EDGE_BRIDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &operator_session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&operator_session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.edges == before.edges + 4U && after.faces == before.faces + 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    sandbox3d_modeling_operator_reset(&operator_session);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_boundary_loop_fill(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_face* removed_face;
    henka_authoring_edge_id hole_edges[4];
    henka_entity entity;
    size_t corner;
    henka_authoring_mesh_counts counts;

    config.application_name = "Henka Boundary Loop Fill Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Loop Fill");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    removed_face = henka_authoring_mesh_get_face(source, 1U);
    HENKA_TEST_ASSERT(removed_face != NULL && removed_face->corner_count == 4U);
    for (corner = 0U; corner < 4U; ++corner)
    {
        hole_edges[corner] = removed_face->edges[corner];
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_remove_face(source, removed_face->id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(source).faces == 5U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, hole_edges[0], false) == HENKA_SUCCESS);
    for (corner = 1U; corner < 4U; ++corner)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, hole_edges[corner], true) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_fill_selected_boundary_loop(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 12U && counts.faces == 6U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 12U && counts.faces == 5U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 12U && counts.faces == 6U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_flip(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_authoring_edge_id interior_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id boundary_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id replacement_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    size_t slot;
    uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;

    config.application_name = "Henka Edge Flip Authoring Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Edge Flip Grid");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_triangulate_face(source, 1U, &(henka_authoring_modeling_report){0}) == HENKA_SUCCESS);
    for (slot = 0U; slot < desc.max_edges; ++slot)
    {
        henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(source, slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(source, edge_id);
        HENKA_TEST_ASSERT(edge != NULL);
        if (edge->face_count == 2U && interior_edge_id == HENKA_AUTHORING_INVALID_ID)
        {
            interior_edge_id = edge_id;
        }
        if (edge->face_count == 1U && boundary_edge_id == HENKA_AUTHORING_INVALID_ID)
        {
            boundary_edge_id = edge_id;
        }
    }
    HENKA_TEST_ASSERT(interior_edge_id != HENKA_AUTHORING_INVALID_ID &&
        boundary_edge_id != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, interior_edge_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_flip_selected_edge(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0 &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)) &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), interior_edge_id) == NULL &&
        sandbox3d_authoring_object_get_selected_component_count(object) == 1U &&
        sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_id) == HENKA_SUCCESS);
    replacement_edge_id = (henka_authoring_edge_id)selected_id;
    HENKA_TEST_ASSERT(replacement_edge_id != interior_edge_id &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), replacement_edge_id) != NULL &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), replacement_edge_id)->face_count == 2U);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), interior_edge_id) != NULL &&
        sandbox3d_authoring_object_get_selected_component_count(object) == 1U &&
        sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_id) == HENKA_SUCCESS &&
        selected_id == interior_edge_id);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), replacement_edge_id) != NULL &&
        sandbox3d_authoring_object_get_selected_component_count(object) == 1U &&
        sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_id) == HENKA_SUCCESS &&
        selected_id == replacement_edge_id);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, boundary_edge_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_flip_selected_edge(object) == HENKA_ERROR_INVALID_ARGUMENT);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0 &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));

    {
        sandbox3d_modeling_operator_session session = {0};
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, interior_edge_id, false) == HENKA_SUCCESS);
        before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
            &session, object, SANDBOX3D_MODELING_OPERATOR_FLIP_EDGE) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
            &session, 0.0f, false, false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
        after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
            &session, object, SANDBOX3D_MODELING_OPERATOR_FLIP_EDGE) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
            &session, 0.0f, false, false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U &&
            sandbox3d_authoring_object_get_selected_component_at(
                object, 0U, &selected_id) == HENKA_SUCCESS &&
            selected_id != interior_edge_id &&
            henka_authoring_mesh_get_edge(
                sandbox3d_authoring_object_get_mesh(object), selected_id) != NULL &&
            henka_authoring_mesh_get_edge(
                sandbox3d_authoring_object_get_mesh(object), selected_id)->face_count == 2U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), interior_edge_id) != NULL);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
        sandbox3d_modeling_operator_reset(&session);
    }

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_dissolve(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_vertex_id vertices[9];
    henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts counts;
    henka_entity entity;

    config.application_name = "Henka Edge Dissolve Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Edge Dissolve Grid");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 2U, vertices, 9U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[1U], vertices[4U], &edge_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_id, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_dissolve_selected_edge(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.edges == 11U && counts.faces == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.edges == 12U && counts.faces == 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.edges == 11U && counts.faces == 3U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_dissolve_batch(void)
{
    const henka_vec3 positions[12] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f},
        {5.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f}, {7.0f, 0.0f, 0.0f},
        {5.0f, 1.0f, 0.0f}, {6.0f, 1.0f, 0.0f}, {7.0f, 1.0f, 0.0f}};
    const size_t face_indices[4][4] = {
        {0U, 1U, 4U, 3U}, {1U, 2U, 5U, 4U},
        {6U, 7U, 10U, 9U}, {7U, 8U, 11U, 10U}};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh_desc desc = {16U, 24U, 8U, 8U};
    henka_authoring_vertex_id vertices[12];
    henka_authoring_edge_id edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Edge Dissolve Batch Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Edge Dissolve Batch Grid");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 12U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            4U, &vertices[index]) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 4U; ++index)
    {
        henka_authoring_vertex_id face[4];
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        size_t corner;
        for (corner = 0U; corner < 4U; ++corner)
        {
            face[corner] = vertices[face_indices[index][corner]];
        }
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face, 4U, 4U, true, &face_id) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[1], vertices[4], &edge_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[7], vertices[10], &edge_ids[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_dissolve_selected_edge(object) == HENKA_SUCCESS);
    {
        const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 12U && counts.faces == 2U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[1], true) == HENKA_SUCCESS);
    {
        sandbox3d_modeling_operator_session session = {0};
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
            &session, object, SANDBOX3D_MODELING_OPERATOR_DISSOLVE_EDGE) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
            &session, 0.0f, false, false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    }
    {
        const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 12U && counts.faces == 2U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_delete(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_vertex_id vertices[9];
    henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts counts;
    henka_entity entity;

    config.application_name = "Henka Edge Delete Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Edge Delete Grid");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 2U, vertices, 9U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[1U], vertices[4U], &edge_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_id, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_delete_selected_edge(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.edges == 7U && counts.faces == 2U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), edge_id) == NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.edges == 12U && counts.faces == 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.edges == 7U && counts.faces == 2U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_loose_edge_delete_batch(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {8U, 8U, 1U, 8U};
    henka_authoring_vertex_id vertices[4];
    henka_authoring_edge_id edge_ids[2];
    henka_authoring_mesh_counts counts;
    sandbox3d_modeling_operator_session session = {0};
    henka_entity entity;

    config.application_name = "Henka Loose Edge Delete Batch Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Loose Edge Delete Batch");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 5U,
        &vertices[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 5U,
        &vertices[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 1.0f}, (henka_vec2){0.0f, 1.0f}, 5U,
        &vertices[2]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){1.0f, 0.0f, 1.0f}, (henka_vec2){1.0f, 1.0f}, 5U,
        &vertices[3]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, vertices[0], vertices[1], true, &edge_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, vertices[2], vertices[3], true, &edge_ids[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 5U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_delete_selected_edge(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 0U && counts.faces == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 2U && counts.faces == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 0U && counts.faces == 0U);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object,
        SANDBOX3D_MODELING_OPERATOR_DELETE_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 0U && counts.faces == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 2U && counts.faces == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 0U && counts.faces == 0U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_large_face_render_bridge(void)
{
    enum { CORNER_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {64U, 128U, 16U, CORNER_COUNT};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts counts;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Large Face Render Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Large Face Render Bridge");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, position, (henka_vec2){position.x, position.y},
            17U, &vertices[index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, vertices, CORNER_COUNT, 17U, true, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 4U, &object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == CORNER_COUNT &&
        counts.edges == CORNER_COUNT && counts.faces == 1U);
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), face_id);
        HENKA_TEST_ASSERT(face != NULL && face->corner_count == CORNER_COUNT &&
            face->material_region == 17U && face->smooth);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}


static void henka_test_sandbox3d_object_authoring_large_face_interactions(void)
{
    enum { CORNER_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {64U, 128U, 16U, CORNER_COUNT};
    const henka_ray face_ray = {
        {0.0f, 0.0f, 3.0f},
        {0.0f, 0.0f, -1.0f}};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_vertex_id ordered_vertices[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    uint32_t hovered_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 before_position;
    henka_vec3 moved_position;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t ordered_count = 0U;
    size_t index;

    config.application_name = "Henka Large Face Interaction Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Large Face Interaction");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, position, (henka_vec2){position.x, position.y},
            29U, &vertices[index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, vertices, CORNER_COUNT, 29U, true, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Large Face Interaction",
        &entity, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_face_ordered_corners(
        object, face_id, ordered_vertices, CORNER_COUNT, &ordered_count) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(ordered_count == CORNER_COUNT);
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        HENKA_TEST_ASSERT(ordered_vertices[index] == vertices[index]);
    }

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_find_component(
        object, face_ray, 100.0f, &hovered_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hovered_id == face_id);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_extreme_face(
        object, (henka_vec3){0.0f, 0.0f, 1.0f}, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == face_id);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_extreme_face_band(
        object, (henka_vec3){0.0f, 0.0f, 1.0f}, true, 0.1f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == face_id);

    before_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), vertices[0U])->position;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_selected_face_normal(
        object, 0.25f) == HENKA_SUCCESS);
    moved_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), vertices[0U])->position;
    HENKA_TEST_ASSERT_FLOAT_CLOSE(moved_position.z, before_position.z + 0.25f, 0.0001f);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), vertices[0U])->position.z,
        before_position.z,
        0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), vertices[0U])->position.z,
        moved_position.z,
        0.0001f);

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}


static void henka_test_sandbox3d_object_authoring_face_edge_delete_batch(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_vertex_id vertices[9];
    henka_authoring_edge_id edge_ids[2];
    henka_authoring_mesh_counts counts;
    sandbox3d_modeling_operator_session session = {0};
    henka_entity entity;

    config.application_name = "Henka Face Edge Delete Batch Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Face Edge Delete Batch");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 2U, vertices, 9U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[0U], vertices[1U], &edge_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[6U], vertices[7U], &edge_ids[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_delete_selected_edge(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.faces == 2U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), edge_ids[0]) == NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), edge_ids[1]) == NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.faces == 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.faces == 2U);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.faces == 2U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.faces == 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 9U && counts.faces == 2U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_face_edge_delete_batch_large_capacity(void)
{
    enum { DELETE_COUNT = 33U, FACE_COUNT = DELETE_COUNT + 1U };
    const henka_authoring_mesh_desc desc = {FACE_COUNT * 3U, FACE_COUNT * 3U, FACE_COUNT, 3U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id vertices[FACE_COUNT][3];
    henka_authoring_edge_id edge_ids[DELETE_COUNT];
    henka_authoring_face_id face_ids[FACE_COUNT];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts counts;
    sandbox3d_modeling_operator_session session = {0};
    henka_entity entity;
    size_t face_index;

    config.application_name = "Henka Large Face Edge Delete Batch Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Large Face Edge Delete Batch");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (face_index = 0U; face_index < FACE_COUNT; ++face_index)
    {
        const float x = (float)face_index * 3.0f;
        const henka_vec3 positions[3] = {
            {x, 0.0f, 0.0f}, {x + 1.0f, 0.0f, 0.0f}, {x, 1.0f, 0.0f}};
        size_t corner;
        const henka_authoring_face* face;
        for (corner = 0U; corner < 3U; ++corner)
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
                source, positions[corner],
                (henka_vec2){positions[corner].x, positions[corner].y},
                4U, &vertices[face_index][corner]) == HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, vertices[face_index], 3U, 4U, true,
            &face_ids[face_index]) == HENKA_SUCCESS);
        face = henka_authoring_mesh_get_face(source, face_ids[face_index]);
        HENKA_TEST_ASSERT(face != NULL && face->corner_count == 3U);
        if (face_index < DELETE_COUNT)
        {
            edge_ids[face_index] = face->edges[0];
        }
    }
    before = henka_authoring_mesh_get_counts(source);
    HENKA_TEST_ASSERT(before.vertices == FACE_COUNT * 3U &&
        before.edges == FACE_COUNT * 3U && before.faces == FACE_COUNT);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 4U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    for (face_index = 0U; face_index < DELETE_COUNT; ++face_index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, edge_ids[face_index], face_index != 0U) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) ==
        DELETE_COUNT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_delete_selected_edge(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices && counts.edges == 3U &&
        counts.faces == 1U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_ids[FACE_COUNT - 1U]) != NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices && counts.edges == before.edges &&
        counts.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices && counts.edges == 3U &&
        counts.faces == 1U);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    for (face_index = 0U; face_index < DELETE_COUNT; ++face_index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, edge_ids[face_index], face_index != 0U) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_DELETE_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices && counts.edges == before.edges &&
        counts.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices && counts.edges == 3U &&
        counts.faces == 1U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    sandbox3d_modeling_operator_reset(&session);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_bevel(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_mesh_counts counts;
    henka_entity entity;

    config.application_name = "Henka Edge Bevel Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Edge Bevel Plane");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_bevel_width(object, 0.2f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bevel_selected_edge(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 6U && counts.edges == 7U && counts.faces == 2U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 6U && counts.edges == 7U && counts.faces == 2U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_multi_edge_bevel(void)
{
    const henka_vec3 positions[8] = {
        {-1.5f, -1.0f, 0.0f}, {-0.5f, -1.0f, 0.0f}, {-0.5f, 0.0f, 0.0f},
        {-1.5f, 0.0f, 0.0f}, {1.5f, -1.0f, 0.0f}, {2.5f, -1.0f, 0.0f},
        {2.5f, 0.0f, 0.0f}, {1.5f, 0.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_authoring_mesh_counts counts;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_entity entity;
    size_t edge_slot;
    size_t index;

    config.application_name = "Henka Multi-Edge Bevel Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Multi-Edge Bevel Quads");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, face_vertices[0], 4U, 0U, true, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, face_vertices[1], 4U, 0U, true, &face_id) == HENKA_SUCCESS);
    for (edge_slot = 0U;
         edge_slot < henka_authoring_mesh_get_desc(source).max_edges;
         ++edge_slot)
    {
        henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_edge* edge;
        const henka_result edge_result = henka_authoring_mesh_get_edge_id_at(
            source, edge_slot, &edge_id);
        HENKA_TEST_ASSERT(edge_result == HENKA_SUCCESS ||
            edge_result == HENKA_ERROR_INVALID_ARGUMENT);
        if (edge_result != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(source, edge_id);
        HENKA_TEST_ASSERT(edge != NULL);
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
    }
    HENKA_TEST_ASSERT(selected_edges[0] != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(selected_edges[1] != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_select_component(
            object, selected_edges[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_select_component(
            object, selected_edges[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_bevel_width(object, 0.1f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bevel_selected_edge(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 14U && counts.faces == 4U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 8U && counts.faces == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 14U && counts.faces == 4U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_connected_interior_edge_bevel(void)
{
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {2.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[3][4] = {
        {1U, 2U, 6U, 5U}, {2U, 3U, 7U, 6U}, {3U, 4U, 8U, 7U}};
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts counts;
    henka_authoring_edge_id edge_id;
    henka_entity entity;
    size_t edge_slot;
    size_t index;

    config.application_name = "Henka Connected Interior Bevel Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Connected Interior Bevel Strip");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 3U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face_vertices[index], 4U, 0U, true,
            &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
    }
    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(source, edge_slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(source, edge_id);
        HENKA_TEST_ASSERT(edge != NULL);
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
    HENKA_TEST_ASSERT(selected_edges[0] != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(selected_edges[1] != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_bevel_width(object, 0.1f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bevel_selected_edge(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 16U && counts.faces == 5U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 16U && counts.faces == 5U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_branching_interior_edge_bevel(void)
{
    const henka_vec3 positions[7] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {-1.0f, 0.0f, 0.0f}, {1.5f, 1.0f, 0.0f}, {-0.5f, 1.5f, 0.0f},
        {-1.5f, -0.5f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[3][4] = {
        {1U, 2U, 5U, 3U}, {1U, 3U, 6U, 4U}, {1U, 4U, 7U, 2U}};
    const henka_authoring_vertex_id selected_pairs[3][2] = {
        {1U, 2U}, {1U, 3U}, {1U, 4U}};
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_edge_id selected_edges[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts counts;
    henka_entity entity;
    size_t edge_slot;
    size_t index;

    config.application_name = "Henka Branching Interior Bevel Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Branching Interior Bevel Fan");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 7U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 3U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face_vertices[index], 4U, 0U, true,
            &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
    }
    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        const henka_authoring_edge* edge;
        henka_authoring_edge_id edge_id;
        size_t pair_index;
        if (henka_authoring_mesh_get_edge_id_at(source, edge_slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(source, edge_id);
        HENKA_TEST_ASSERT(edge != NULL);
        if (edge->face_count != 2U) continue;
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
    HENKA_TEST_ASSERT(selected_edges[0] != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(selected_edges[1] != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(selected_edges[2] != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[2], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices + 7U &&
        counts.edges == before.edges + 15U && counts.faces == before.faces + 9U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices + 7U &&
        counts.edges == before.edges + 15U && counts.faces == before.faces + 9U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_edges[2], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.1f, false, false) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.1f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices + 8U &&
        counts.edges == before.edges + 15U && counts.faces == before.faces + 4U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices + 8U &&
        counts.edges == before.edges + 15U && counts.faces == before.faces + 4U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_adaptive_isolated_loop_cut(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc tight = {4U, 4U, 1U, 4U};
    config.application_name = "Adaptive isolated loop cut";
    config.window_width = 320;
    config.window_height = 240;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    const henka_entity entity = henka_scene_create_entity_named(scene, "Tightly reserved quad");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(&tight, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    const henka_authoring_mesh* original = sandbox3d_authoring_object_get_mesh(object);
    const uint64_t revision = sandbox3d_authoring_object_get_geometry_revision(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_loop_cut_selected_face_multi(object, 2U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) == original);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object) == revision);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) == original);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_face_multi(object, SIZE_MAX) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) == original);
    bool succeeded = false;
    for (size_t budget = 0U; budget < 512U; ++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result result = sandbox3d_authoring_object_loop_cut_selected_face_multi(object, 2U);
        henka_memory_test_disable_failures();
        if (result == HENKA_SUCCESS) { succeeded = true; break; }
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) == original);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object) == revision);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == 1U);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(original));
        const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(original);
        HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    }
    HENKA_TEST_ASSERT(succeeded);
    const henka_authoring_mesh* grown = sandbox3d_authoring_object_get_mesh(object);
    henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(grown);
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(grown));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(grown, 1U) != NULL);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    const henka_authoring_mesh_desc restored = henka_authoring_mesh_get_desc(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(restored.max_vertices == tight.max_vertices && restored.max_edges == tight.max_edges &&
        restored.max_faces == tight.max_faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_loop_cut(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_mesh_counts counts;
    henka_entity entity;

    config.application_name = "Henka Quad Face Cut Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Quad Face Cut Plane");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_face_at_factor(object, 0.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_face_at_factor(object, 1.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_loop_cut_selected_face_at_factor(object, 0.25f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_loop_cut_selected_face_at_factor(object, 0.25f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 6U && counts.edges == 7U && counts.faces == 2U);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_face(object) != HENKA_AUTHORING_INVALID_ID &&
        henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object),
            sandbox3d_authoring_object_get_selected_face(object)) != NULL);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_loop_cut_selected_face_multi(object, 2U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_face_multi(object, 2U) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_face_at_factor(object, 0.25f) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 6U && counts.edges == 7U && counts.faces == 2U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_face(object) != HENKA_AUTHORING_INVALID_ID &&
        henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object),
            sandbox3d_authoring_object_get_selected_face(object)) != NULL);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 6U && counts.edges == 7U && counts.faces == 2U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_multi_face_loop_cut(void)
{
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f},
        {4.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    size_t index;

    config.application_name = "Henka Isolated Multi-Face Loop Cut Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Isolated Multi-Face Loop Cut");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){16U, 32U, 8U, 8U}, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){positions[index].x, positions[index].y},
            0U, &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, face_vertices[0], 4U, 0U, true, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, face_vertices[1], 4U, 0U, true, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 2U, true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_loop_cut_selected_faces_at_factor(
        object, 0.5f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_loop_cut_selected_faces_at_factor(
        object, 0.5f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 6U && after.faces == before.faces + 2U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) !=
        HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 6U && after.faces == before.faces + 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_faces_at_factor(
        object, 0.5f) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 6U && after.faces == before.faces + 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_quad_strip_loop_cut(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id faces[3][4] = {
        {1U, 2U, 3U, 4U}, {2U, 5U, 6U, 3U}, {5U, 7U, 8U, 6U}};
    henka_authoring_edge_id edge_id;
    henka_authoring_edge_id start_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts counts;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Quad Strip Loop Cut Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Quad Strip Loop Cut");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){(float)(index % 4U), (float)(index / 4U)}, 0U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 3U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, faces[index], 4U, 0U, true,
            &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < henka_authoring_mesh_get_desc(source).max_edges; ++index)
    {
        if (henka_authoring_mesh_get_edge_id_at(source, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(source, edge_id);
            if (edge != NULL && edge->face_count == 1U &&
                ((edge->vertices[0] == 1U && edge->vertices[1] == 4U) ||
                 (edge->vertices[0] == 4U && edge->vertices[1] == 1U)))
            {
                start_edge_id = edge_id;
                break;
            }
        }
    }
    HENKA_TEST_ASSERT(start_edge_id != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_face(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 17U && counts.faces == 6U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 17U && counts.faces == 6U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_loop_cut_selected_face_multi(
        object, 2U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_face_multi(
        object, 2U) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 16U && counts.edges == 24U && counts.faces == 9U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 16U && counts.edges == 24U && counts.faces == 9U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_loop_cut_selected_quad_strip_multi(
        object, 2U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_quad_strip_multi(
        object, 2U) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 16U && counts.faces == 9U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 16U && counts.faces == 9U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_quad_strip_batch_loop_cut(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f},
        {6.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    const henka_authoring_vertex_id faces[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts counts;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Quad Strip Batch Loop Cut Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Quad Strip Batch Loop Cut");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 2U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, faces[index], 4U, (uint32_t)index, true,
            &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 2U, true) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_preview_loop_cut_selected_quad_strips_multi(object, 2U) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_preview_loop_cut_selected_quad_strips_multi(object, 2U) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices + 8U &&
        counts.edges == before.edges + 12U && counts.faces == before.faces + 4U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices + 8U &&
        counts.faces == before.faces + 4U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_connected_quad_strip_batch_loop_cut(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 16U};
    const henka_vec3 positions[9] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f},
        {0.0f, 2.0f, 0.0f}, {1.0f, 2.0f, 0.0f}, {2.0f, 2.0f, 0.0f}};
    const size_t face_indices[4][4] = {
        {0U, 1U, 4U, 3U}, {1U, 2U, 5U, 4U},
        {3U, 4U, 7U, 6U}, {4U, 5U, 8U, 7U}};
    henka_authoring_vertex_id vertices[9];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts counts;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Connected Quad Strip Batch Loop Cut Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Connected Quad Strip Batch Loop Cut");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 9U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index],
            (henka_vec2){positions[index].x / 2.0f, positions[index].y / 2.0f},
            17U, &vertices[index]) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 4U; ++index)
    {
        const henka_authoring_vertex_id face_vertices[4] = {
            vertices[face_indices[index][0U]], vertices[face_indices[index][1U]],
            vertices[face_indices[index][2U]], vertices[face_indices[index][3U]]};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face_vertices, 4U, 17U, true,
            &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 2U, true) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_preview_loop_cut_selected_quad_strips_multi(object, 2U) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_preview_loop_cut_selected_quad_strips_multi(object, 2U) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices + 12U &&
        counts.faces == before.faces + 8U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == before.vertices + 12U &&
        counts.faces == before.faces + 8U &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_intersecting_quad_strip_network_loop_cut(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 16U};
    const henka_vec3 positions[9] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f},
        {0.0f, 2.0f, 0.0f}, {1.0f, 2.0f, 0.0f}, {2.0f, 2.0f, 0.0f}};
    const size_t face_indices[4][4] = {
        {0U, 1U, 4U, 3U}, {1U, 2U, 5U, 4U},
        {3U, 4U, 7U, 6U}, {4U, 5U, 8U, 7U}};
    henka_authoring_vertex_id vertices[9];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts committed;
    henka_authoring_mesh_counts counts;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Intersecting Quad Strip Network Loop Cut Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Intersecting Quad Strip Network");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 9U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index],
            (henka_vec2){positions[index].x / 2.0f, positions[index].y / 2.0f},
            17U, &vertices[index]) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 4U; ++index)
    {
        const henka_authoring_vertex_id face_vertices[4] = {
            vertices[face_indices[index][0U]], vertices[face_indices[index][1U]],
            vertices[face_indices[index][2U]], vertices[face_indices[index][3U]]};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face_vertices, 4U, 17U, true,
            &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 4U, true) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_preview_loop_cut_selected_quad_strips_multi(object, 1U) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_preview_loop_cut_selected_quad_strips_multi(object, 1U) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object) == HENKA_SUCCESS);
    committed = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(committed.vertices > before.vertices &&
        committed.faces > before.faces &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    for (index = 0U; index < henka_authoring_mesh_get_desc(
             sandbox3d_authoring_object_get_mesh(object)).max_faces; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(
                sandbox3d_authoring_object_get_mesh(object), index, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), face_id);
        HENKA_TEST_ASSERT(face != NULL && face->material_region == 17U && face->smooth);
    }

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&committed, &counts, sizeof(committed)) == 0 &&
        henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_edge_loop_slide(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_authoring_vertex_id vertices[12];
    henka_authoring_edge_id loop_edge;
    henka_authoring_vertex_id loop_vertices[4] = {2U, 5U, 8U, 11U};
    sandbox3d_modeling_operator_session operator_session = {0};
    float operator_baseline_x = 0.0f;
    henka_entity entity;
    size_t row;

    config.application_name = "Henka Edge Loop Slide Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Edge Loop Slide Grid");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 3U, vertices, 12U) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[1], vertices[4], &loop_edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, loop_edge, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_edge_loop(object) ==
        HENKA_SUCCESS);
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), loop_vertices[0]);
        HENKA_TEST_ASSERT(vertex != NULL);
        operator_baseline_x = vertex->position.x;
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object,
        SANDBOX3D_MODELING_OPERATOR_EDGE_SLIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &operator_session, 0.25f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    for (row = 0U; row < 4U; ++row)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), loop_vertices[row]);
        HENKA_TEST_ASSERT(vertex != NULL);
        HENKA_TEST_ASSERT(fabsf(vertex->position.x - operator_baseline_x) < 0.0001f);
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&operator_session) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object,
        SANDBOX3D_MODELING_OPERATOR_EDGE_SLIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(
        &operator_session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &operator_session, "-0.25", 5U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(
        &operator_session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(operator_session.amount, -0.25f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&operator_session) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    for (row = 0U; row < 4U; ++row)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), loop_vertices[row]);
        HENKA_TEST_ASSERT(vertex != NULL);
        HENKA_TEST_ASSERT(fabsf(vertex->position.x - operator_baseline_x) < 0.0001f);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_slide_selected_edge_loop(
        object, 0.5f) == HENKA_SUCCESS);
    for (row = 0U; row < 4U; ++row)
    {
        const henka_authoring_vertex* vertex =
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), loop_vertices[row]);
        HENKA_TEST_ASSERT(vertex != NULL);
        HENKA_TEST_ASSERT(fabsf(vertex->position.x - 1.5f) < 0.0001f);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    for (row = 0U; row < 4U; ++row)
    {
        const henka_authoring_vertex* vertex =
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), loop_vertices[row]);
        HENKA_TEST_ASSERT(vertex != NULL);
        HENKA_TEST_ASSERT(fabsf(vertex->position.x - 1.0f) < 0.0001f);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, loop_edge, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_edge_loop(object) ==
        HENKA_SUCCESS);
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_batch_edge_loop_slide(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 8U};
    henka_authoring_vertex_id first_vertices[12];
    henka_authoring_vertex_id second_vertices[12];
    henka_authoring_edge_id first_loop[3];
    henka_authoring_edge_id second_loop[3];
    henka_authoring_edge_id selected[6];
    sandbox3d_modeling_operator_session session = {0};
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Batch Edge Loop Slide Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 3U, first_vertices, 12U) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 3U, second_vertices, 12U) ==
        HENKA_SUCCESS);
    for (index = 0U; index < 12U; ++index)
    {
        const henka_authoring_vertex* vertex =
            henka_authoring_mesh_get_vertex(source, second_vertices[index]);
        HENKA_TEST_ASSERT(vertex != NULL);
        HENKA_TEST_ASSERT(henka_authoring_mesh_set_vertex_position(
            source, second_vertices[index],
            (henka_vec3){vertex->position.x + 4.0f, vertex->position.y,
                         vertex->position.z}) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 3U; ++index)
    {
        HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
            source, first_vertices[1U + index * 3U],
            first_vertices[4U + index * 3U], &first_loop[index]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
            source, second_vertices[1U + index * 3U],
            second_vertices[4U + index * 3U], &second_loop[index]) == HENKA_SUCCESS);
        selected[index] = first_loop[index];
        selected[3U + index] = second_loop[index];
    }
    entity = henka_scene_create_entity_named(scene, "Batch Edge Loop Slide Grid");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_replace_component_selection(
        object, (const uint32_t*)selected, 6U, selected[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 6U);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_SLIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    for (index = 0U; index < 4U; ++index)
    {
        const henka_authoring_vertex* first = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), first_vertices[1U + index * 3U]);
        const henka_authoring_vertex* second = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), second_vertices[1U + index * 3U]);
        HENKA_TEST_ASSERT(first != NULL && second != NULL);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(first->position.x, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(second->position.x, 5.0f, 0.0001f);
    }
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EDGE_SLIDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    for (index = 0U; index < 4U; ++index)
    {
        const henka_authoring_vertex* first = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), first_vertices[1U + index * 3U]);
        const henka_authoring_vertex* second = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), second_vertices[1U + index * 3U]);
        HENKA_TEST_ASSERT(first != NULL && second != NULL);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(first->position.x, 1.5f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(second->position.x, 5.5f, 0.0001f);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_modeling_operator_reset(&session);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_closed_quad_ring_loop_cut(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_authoring_vertex_id vertices[8];
    henka_authoring_edge_id closed_slide_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts counts;
    henka_entity entity;
    size_t edge_slot;

    config.application_name = "Henka Closed Quad Ring Loop Cut Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Closed Quad Ring Loop Cut");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_closed_quad_ring(source, vertices, 8U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_loop_cut_selected_face(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 20U && counts.faces == 8U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 12U && counts.faces == 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 12U && counts.edges == 20U && counts.faces == 8U);

    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(
                sandbox3d_authoring_object_get_mesh(object), edge_slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), edge_id);
        if (edge != NULL && edge->face_count == 2U &&
            edge->vertices[0] >= 9U && edge->vertices[0] <= 12U &&
            edge->vertices[1] >= 9U && edge->vertices[1] <= 12U)
        {
            closed_slide_edge = edge_id;
            break;
        }
    }
    HENKA_TEST_ASSERT(closed_slide_edge != HENKA_AUTHORING_INVALID_ID);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, closed_slide_edge, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_edge_loop(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 4U);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_slide_selected_edge_loop(object, 0.5f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == counts.vertices &&
        henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).edges == counts.edges &&
        henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces == counts.faces);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_interior_edge_bevel(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[6] = {
        {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {-1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id first_face[] = {1U, 2U, 3U, 4U};
    const henka_authoring_vertex_id second_face[] = {2U, 5U, 6U, 3U};
    henka_authoring_mesh_counts counts;
    henka_authoring_edge_id shared_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge_id;
    sandbox3d_modeling_operator_session operator_session = {0};
    henka_entity entity;
    size_t index;

    config.application_name = "Henka Interior Edge Bevel Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Interior Edge Bevel Patch");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 6U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
            &(henka_authoring_vertex_id){0U}) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, first_face, 4U, 0U, true, &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, second_face, 4U, 0U, true, &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
    for (index = 0U; index < henka_authoring_mesh_get_desc(source).max_edges; ++index)
    {
        if (henka_authoring_mesh_get_edge_id_at(source, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(source, edge_id);
            if (edge != NULL && edge->face_count == 2U &&
                ((edge->vertices[0] == 2U && edge->vertices[1] == 3U) ||
                 (edge->vertices[0] == 3U && edge->vertices[1] == 2U)))
            {
                shared_edge = edge_id;
                break;
            }
        }
    }
    HENKA_TEST_ASSERT(shared_edge != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, shared_edge, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_bevel_width(object, 0.2f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_bevel_selected_edge(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 6U && counts.edges == 7U && counts.faces == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, shared_edge, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &operator_session, 0.2f, false, false) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 6U && counts.edges == 7U && counts.faces == 2U);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&operator_session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &operator_session, object, SANDBOX3D_MODELING_OPERATOR_BEVEL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &operator_session, 0.2f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&operator_session) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 8U && counts.edges == 10U && counts.faces == 3U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_vertex_extrude(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_mesh_counts counts;
    henka_entity entity;

    config.application_name = "Henka Vertex Extrude Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Vertex Extrude Plane");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_extrude_selected_vertex(object, 0.5f) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 5U && counts.edges == 7U && counts.faces == 3U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == 5U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 4U && counts.edges == 4U && counts.faces == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    counts = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(counts.vertices == 5U && counts.edges == 7U && counts.faces == 3U);

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_closed_vertex_fan(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 4U};
    const henka_vec3 ring_positions[4] = {
        {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {-1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
    henka_authoring_vertex_id center_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id ring_ids[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id face_vertices[3];
    henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts undone;
    size_t material_three_faces = 0U;
    size_t material_four_faces = 0U;
    size_t smooth_faces = 0U;
    size_t flat_faces = 0U;
    size_t index;
    henka_entity entity;

    config.application_name = "Henka Closed Vertex Fan Authoring Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Closed Vertex Fan");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.5f, 0.5f}, 3U,
        &center_id) == HENKA_SUCCESS);
    for (index = 0U; index < 4U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, ring_positions[index], (henka_vec2){0.0f, 0.0f}, 3U,
            &ring_ids[index]) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 4U; ++index)
    {
        face_vertices[0] = center_id;
        face_vertices[1] = ring_ids[index];
        face_vertices[2] = ring_ids[(index + 1U) % 4U];
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, face_vertices, 3U,
            index % 2U == 0U ? 3U : 4U,
            index % 2U == 0U,
            &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, center_id, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_extrude_selected_vertex(
        object, 0.5f) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    new_vertex_id = (henka_authoring_vertex_id)(before.vertices + 1U);
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U &&
        after.edges == before.edges && after.faces == before.faces &&
        henka_authoring_mesh_get_vertex_edge_count(
            sandbox3d_authoring_object_get_mesh(object), center_id) == 0U &&
        henka_authoring_mesh_get_vertex_edge_count(
            sandbox3d_authoring_object_get_mesh(object), new_vertex_id) == 4U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)) &&
        sandbox3d_authoring_object_get_active_component_id(object) == new_vertex_id);
    for (index = 0U; index < desc.max_faces; ++index)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(
                sandbox3d_authoring_object_get_mesh(object), index, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), face_id);
        HENKA_TEST_ASSERT(face != NULL &&
            (face->material_region == 3U || face->material_region == 4U));
        if (face->material_region == 3U) ++material_three_faces;
        if (face->material_region == 4U) ++material_four_faces;
        if (face->smooth) ++smooth_faces;
        else ++flat_faces;
    }
    HENKA_TEST_ASSERT(material_three_faces == 2U && material_four_faces == 2U &&
        smooth_faces == 2U && flat_faces == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    undone = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(undone.vertices == before.vertices &&
        undone.edges == before.edges && undone.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == center_id);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == new_vertex_id);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_vertex_operations(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    henka_authoring_mesh* quad_source = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_vertex_id loose_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id quad_vertices[4];
    const size_t allocations_before = henka_memory_get_allocation_count();

    config.application_name = "Henka Authoring Vertex Operations Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);

    desc = henka_authoring_mesh_desc_default();
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 1.0f, 1.0f, 1.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source,
        (henka_vec3){2.0f, 0.0f, 0.0f},
        (henka_vec2){0.0f, 0.0f},
        0U,
        &loose_vertex) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));

    {
        henka_entity entity = HENKA_INVALID_ENTITY;
        sandbox3d_authoring_object* object = NULL;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
            engine, scene, source, "Merge Center", &entity, &object) == HENKA_SUCCESS);
        sandbox3d_authoring_object_set_selection_mode(
            object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 2U, true) == HENKA_SUCCESS);
        before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_merge_selected_vertices_center(object) == HENKA_SUCCESS);
        after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
        henka_test_destroy_authoring_object(scene, entity, object);
    }

    {
        henka_entity entity = HENKA_INVALID_ENTITY;
        sandbox3d_authoring_object* object = NULL;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
            engine, scene, source, "Merge Active", &entity, &object) == HENKA_SUCCESS);
        sandbox3d_authoring_object_set_selection_mode(
            object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 2U, true) == HENKA_SUCCESS);
        before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_merge_selected_vertices_active(object) == HENKA_SUCCESS);
        after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
        henka_test_destroy_authoring_object(scene, entity, object);
    }

    {
        henka_entity entity = HENKA_INVALID_ENTITY;
        sandbox3d_authoring_object* object = NULL;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
            engine, scene, source, "Merge By Distance", &entity, &object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_merge_distance(object, 2.0f) == HENKA_SUCCESS);
        sandbox3d_authoring_object_set_selection_mode(
            object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 2U, true) == HENKA_SUCCESS);
        before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_merge_selected_vertices_by_distance(object) == HENKA_SUCCESS);
        after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
        henka_test_destroy_authoring_object(scene, entity, object);
    }

    {
        henka_entity entity = HENKA_INVALID_ENTITY;
        sandbox3d_authoring_object* object = NULL;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
            engine, scene, source, "Dissolve Vertex", &entity, &object) == HENKA_SUCCESS);
        sandbox3d_authoring_object_set_selection_mode(
            object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, loose_vertex, false) == HENKA_SUCCESS);
        before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_dissolve_selected_vertices(object) == HENKA_SUCCESS);
        after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U);
        HENKA_TEST_ASSERT(after.faces == before.faces);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
        henka_test_destroy_authoring_object(scene, entity, object);
    }

    {
        henka_entity entity = HENKA_INVALID_ENTITY;
        sandbox3d_authoring_object* object = NULL;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
            engine, scene, source, "Delete Vertex", &entity, &object) == HENKA_SUCCESS);
        sandbox3d_authoring_object_set_selection_mode(
            object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, loose_vertex, false) == HENKA_SUCCESS);
        before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_delete_selected_vertices(object) == HENKA_SUCCESS);
        after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(after.vertices == before.vertices - 1U);
        HENKA_TEST_ASSERT(after.faces == before.faces);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
        henka_test_destroy_authoring_object(scene, entity, object);
    }

    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &quad_source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(
        quad_source, 1U, 1U, quad_vertices, sizeof(quad_vertices) / sizeof(quad_vertices[0])) == HENKA_SUCCESS);
    {
        henka_entity entity = HENKA_INVALID_ENTITY;
        sandbox3d_authoring_object* object = NULL;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
            engine, scene, quad_source, "Connect Vertices", &entity, &object) == HENKA_SUCCESS);
        sandbox3d_authoring_object_set_selection_mode(
            object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, quad_vertices[0], false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, quad_vertices[3], true) == HENKA_SUCCESS);
        before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_connect_selected_vertices(object) == HENKA_SUCCESS);
        after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(after.faces == before.faces + 1U);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
        henka_test_destroy_authoring_object(scene, entity, object);
    }

    {
        henka_entity entity = HENKA_INVALID_ENTITY;
        sandbox3d_authoring_object* object = NULL;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
            engine, scene, source, "Bevel Vertex", &entity, &object) == HENKA_SUCCESS);
        sandbox3d_authoring_object_set_selection_mode(
            object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_bevel_width(object, 0.05f) == HENKA_SUCCESS);
        before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_bevel_selected_vertices(object) == HENKA_SUCCESS);
        after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
        HENKA_TEST_ASSERT(after.vertices > before.vertices);
        HENKA_TEST_ASSERT(after.faces > before.faces);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
        henka_test_destroy_authoring_object(scene, entity, object);
    }

    henka_authoring_mesh_destroy(quad_source);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);
}

static void henka_test_sandbox3d_modeling_operator_rip_vertex_face(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_authoring_vertex_id loose_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts current;
    henka_entity entity = HENKA_INVALID_ENTITY;
    uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
    uint32_t ripped_id;
    henka_authoring_mesh* batch_source = NULL;
    sandbox3d_authoring_object* batch_object = NULL;
    sandbox3d_modeling_operator_session batch_session = {0};
    henka_authoring_vertex_id batch_centers[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id batch_rings[2][4];
    henka_authoring_mesh_counts batch_before;
    henka_authoring_mesh_counts batch_after;
    henka_entity batch_entity = HENKA_INVALID_ENTITY;
    size_t batch_component;
    size_t batch_index;

    config.application_name = "Henka Rip Vertex Face Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &desc, 1.0f, 1.0f, 1.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f},
        0U, &loose_vertex) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Rip Vertex Face Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_RIP_VERTEX_FACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    ripped_id = sandbox3d_modeling_operator_get_created_component_id(&session);
    HENKA_TEST_ASSERT(ripped_id != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    current = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &current, sizeof(before)) == 0);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_RIP_VERTEX_FACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    ripped_id = sandbox3d_modeling_operator_get_created_component_id(&session);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U &&
        after.edges == before.edges + 2U && after.faces == before.faces &&
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), ripped_id) != NULL &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_id) == HENKA_SUCCESS && selected_id == ripped_id);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    current = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &current, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    batch_entity = henka_scene_create_entity_named(scene, "Batch Rip Vertex Face Operator");
    HENKA_TEST_ASSERT(batch_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &(henka_authoring_mesh_desc){16U, 32U, 16U, 16U}, &batch_source) == HENKA_SUCCESS);
    memset(batch_rings, 0, sizeof(batch_rings));
    for (batch_component = 0U; batch_component < 2U; ++batch_component)
    {
        const float origin_x = batch_component == 0U ? 0.0f : 4.0f;
        const henka_vec3 ring_positions[4] = {
            {origin_x + 1.0f, 0.0f, 0.0f}, {origin_x, 1.0f, 0.0f},
            {origin_x - 1.0f, 0.0f, 0.0f}, {origin_x, -1.0f, 0.0f}};
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            batch_source, (henka_vec3){origin_x, 0.0f, 0.0f},
            (henka_vec2){0.5f, 0.5f}, 7U, &batch_centers[batch_component]) == HENKA_SUCCESS);
        for (batch_index = 0U; batch_index < 4U; ++batch_index)
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
                batch_source, ring_positions[batch_index], (henka_vec2){0.0f, 0.0f}, 7U,
                &batch_rings[batch_component][batch_index]) == HENKA_SUCCESS);
        }
        for (batch_index = 0U; batch_index < 4U; ++batch_index)
        {
            const henka_authoring_vertex_id face_vertices[3] = {
                batch_centers[batch_component],
                batch_rings[batch_component][batch_index],
                batch_rings[batch_component][(batch_index + 1U) % 4U]};
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
                batch_source, face_vertices, 3U, 7U, true,
                &(henka_authoring_face_id){0U}) == HENKA_SUCCESS);
        }
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, batch_entity, batch_source, 8U, &batch_object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(batch_source);
    batch_source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        batch_object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        batch_object, batch_centers[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        batch_object, batch_centers[1], true) == HENKA_SUCCESS);
    batch_before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(batch_object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &batch_session, batch_object,
        SANDBOX3D_MODELING_OPERATOR_RIP_VERTEX_FACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &batch_session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(batch_object));
    batch_after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(batch_object));
    HENKA_TEST_ASSERT(memcmp(&batch_before, &batch_after, sizeof(batch_before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&batch_session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &batch_session, batch_object,
        SANDBOX3D_MODELING_OPERATOR_RIP_VERTEX_FACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &batch_session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&batch_session) == HENKA_SUCCESS);
    batch_after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(batch_object));
    HENKA_TEST_ASSERT(batch_after.vertices == batch_before.vertices + 2U &&
        batch_after.edges == batch_before.edges + 4U &&
        batch_after.faces == batch_before.faces &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(batch_object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(batch_object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        batch_object, 0U, &selected_id) == HENKA_SUCCESS &&
        selected_id != HENKA_AUTHORING_INVALID_ID && selected_id != batch_centers[0] &&
        selected_id != batch_centers[1]);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        batch_object, 1U, &ripped_id) == HENKA_SUCCESS &&
        ripped_id != HENKA_AUTHORING_INVALID_ID && ripped_id != selected_id &&
        ripped_id != batch_centers[0] && ripped_id != batch_centers[1]);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(batch_object) == HENKA_SUCCESS);
    current = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(batch_object));
    HENKA_TEST_ASSERT(memcmp(&batch_before, &current, sizeof(batch_before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(batch_object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(batch_object)).vertices == batch_after.vertices);
    sandbox3d_authoring_object_destroy(batch_object);
    batch_object = NULL;

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, loose_vertex, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_RIP_VERTEX_FACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    current = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &current, sizeof(before)) == 0);
    sandbox3d_modeling_operator_reset(&session);

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_connect_vertices(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_vertex_id vertices[4] = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity;

    config.application_name = "Henka Connect Vertices Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Connect Vertices Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 1U, 1U, vertices, 4U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, vertices[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, vertices[3], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_CONNECT) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.state == SANDBOX3D_MODELING_OPERATOR_STATE_PREVIEW);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_CONNECT) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.faces == before.faces + 1U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).faces == before.faces + 1U);

    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_transform_components(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_vec3 before_position;
    henka_vec3 after_position;

    config.application_name = "Henka Component Transform Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Component Transform Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(
        source, 0U, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, face_id, false) == HENKA_SUCCESS);
    before_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U)->position;

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_TRANSFORM) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_transform(
        &session,
        (henka_vec3){1.25f, 1.0f, 1.0f},
        (henka_vec3){0.0f, 1.0f, 0.0f},
        0.35f,
        SANDBOX3D_AUTHORING_PIVOT_MEDIAN,
        SANDBOX3D_AUTHORING_ORIENTATION_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
        before_position.x,
        0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
        before_position.x,
        0.0001f);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_TRANSFORM) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_transform(
        &session,
        (henka_vec3){1.25f, 1.0f, 1.0f},
        (henka_vec3){0.0f, 1.0f, 0.0f},
        0.35f,
        SANDBOX3D_AUTHORING_PIVOT_MEDIAN,
        SANDBOX3D_AUTHORING_ORIENTATION_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U)->position;
    HENKA_TEST_ASSERT(after_position.x != before_position.x ||
        after_position.z != before_position.z);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
        before_position.x,
        0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_component_gizmo_transaction(void)
{
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    sandbox3d_authoring_object* object=NULL;
    henka_authoring_mesh* source=NULL;
    const henka_authoring_mesh_desc desc={32U,64U,32U,8U};
    henka_authoring_face_id face=HENKA_AUTHORING_INVALID_ID;
    henka_entity entity;
    henka_transform world=henka_transform_identity(), unchanged;
    henka_vec3 pivot,before;
    henka_quat basis;
    config.application_name="Component Gizmo Transaction";
    config.window_width=320;config.window_height=240;config.enable_vsync=false;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    entity=henka_scene_create_entity_named(scene,"Gizmo source");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(&desc,2.0f,2.0f,&source)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(source,0,&face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(engine,scene,entity,source,8,&object)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    world.position=(henka_vec3){10,3,5};
    world.scale=(henka_vec3){2,3,4};
    world.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},HENKA_PI*0.5f);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entity,world)==HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,face,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_component_gizmo_frame(object,
        SANDBOX3D_AUTHORING_PIVOT_MEDIAN,SANDBOX3D_AUTHORING_ORIENTATION_WORLD,&pivot,&basis)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(pivot.x,10.0f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(pivot.y,3.0f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(pivot.z,5.0f,0.0001f);
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(object);
    const henka_authoring_vertex_id vertex=henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),face)->vertices[0];
    before=henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),vertex)->position;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_component_gizmo(object,
        SANDBOX3D_AUTHORING_PIVOT_MEDIAN,basis,(henka_vec3){4,0,0},henka_quat_identity(),(henka_vec3){1,1,1})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.z,before.z+1.0f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),vertex)->position.z,before.z,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    /* A later mouse frame must evaluate from the committed source, not stack
     * another complete displacement over the previous preview. */
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_component_gizmo(object,
        SANDBOX3D_AUTHORING_PIVOT_MEDIAN,basis,(henka_vec3){8,0,0},henka_quat_identity(),(henka_vec3){1,1,1})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.z,before.z+2.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_component_gizmo_frame(object,
        SANDBOX3D_AUTHORING_PIVOT_MEDIAN,SANDBOX3D_AUTHORING_ORIENTATION_LOCAL,&pivot,&basis)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_component_gizmo(object,
        SANDBOX3D_AUTHORING_PIVOT_MEDIAN,basis,(henka_vec3){0},henka_quat_identity(),(henka_vec3){2,1,1})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.x,before.x*2.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision+1);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&unchanged)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged.scale.x,world.scale.x,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(unchanged.position.x,world.position.x,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),vertex)->position.x,before.x,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),vertex)->position.x,before.x*2.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_component_gizmo(object,
        SANDBOX3D_AUTHORING_PIVOT_MEDIAN,basis,(henka_vec3){0},
        henka_quat_from_axis_angle((henka_vec3){0,1,0},HENKA_PI*0.5f),(henka_vec3){1,1,1})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.x,before.z*2.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object)==face);
    /* Keyboard G/R/S share the same world-basis component preview authority.
     * Axis changes regenerate from the unchanged source, numeric scale uses
     * a multiplier, and Escape does not create a source revision. */
    sandbox3d_modeling_operator_session gesture={0};
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin_component_gesture(&gesture,object,
        SANDBOX3D_COMPONENT_GESTURE_MOVE,SANDBOX3D_AUTHORING_PIVOT_MEDIAN,
        SANDBOX3D_AUTHORING_ORIENTATION_WORLD)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&gesture,4.0f,false,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.z,before.z+1.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(&gesture,SANDBOX3D_MODELING_OPERATOR_AXIS_Y)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&gesture,0.0f,false,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.y,before.y+4.0f/3.0f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.z,before.z,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&gesture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin_component_gesture(&gesture,object,
        SANDBOX3D_COMPONENT_GESTURE_ROTATE,SANDBOX3D_AUTHORING_PIVOT_MEDIAN,
        SANDBOX3D_AUTHORING_ORIENTATION_LOCAL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&gesture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(&gesture,"90",2)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&gesture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.x,before.z*2.0f,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&gesture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin_component_gesture(&gesture,object,
        SANDBOX3D_COMPONENT_GESTURE_SCALE,SANDBOX3D_AUTHORING_PIVOT_MEDIAN,
        SANDBOX3D_AUTHORING_ORIENTATION_LOCAL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(&gesture,SANDBOX3D_MODELING_OPERATOR_AXIS_X)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&gesture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(&gesture,"2",1)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&gesture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.x,before.x*2.0f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_display_mesh(object),vertex)->position.z,before.z,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&gesture)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),vertex)->position.x,before.x,0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)!=HENKA_SUCCESS);
    sandbox3d_modeling_operator_reset(&gesture);
    /* The Normal handle uses the same transformed winding as selection,
     * including a reflection along a tangent. */
    henka_vec3 local_normal;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_normal(
        sandbox3d_authoring_object_get_mesh(object),face,&local_normal)==HENKA_SUCCESS);
    for (int reflection=0;reflection<3;++reflection)
    {
        world.scale.x=reflection>0?-2.0f:2.0f;
        world.scale.z=reflection>1?-4.0f:4.0f;
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entity,world)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_component_gizmo_frame(object,
            SANDBOX3D_AUTHORING_PIVOT_ACTIVE,SANDBOX3D_AUTHORING_ORIENTATION_NORMAL,
            &pivot,&basis)==HENKA_SUCCESS);
        const henka_vec3 axis=henka_quat_rotate_vec3(basis,(henka_vec3){0,0,1});
        HENKA_TEST_ASSERT_FLOAT_CLOSE(axis.y,reflection==1?-local_normal.y:local_normal.y,.0001f);
    }
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_proportional_move(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
    uint32_t neighbor_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 selected_before;
    henka_vec3 neighbor_before;
    henka_vec3 selected_after;
    henka_vec3 neighbor_after;

    config.application_name = "Henka Proportional Move Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Proportional Move Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    selected_before = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U)->position;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_edge_at(
        sandbox3d_authoring_object_get_mesh(object), 1U, 0U, &edge_id) == HENKA_SUCCESS);
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), edge_id);
        HENKA_TEST_ASSERT(edge != NULL);
        neighbor_id = edge->vertices[0] == 1U ? edge->vertices[1] : edge->vertices[0];
    }
    neighbor_before = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), neighbor_id)->position;

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_PROPORTIONAL_MOVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_proportional_ring_count(
        &session, 9U) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_proportional_ring_count(
        &session, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.4f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_PROPORTIONAL_MOVE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_proportional_ring_count(
        &session, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.4f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    selected_after = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U)->position;
    neighbor_after = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), neighbor_id)->position;
    HENKA_TEST_ASSERT_FLOAT_CLOSE(selected_after.y, selected_before.y + 0.4f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(neighbor_after.y, neighbor_before.y + 0.2f, 0.0001f);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_smooth_vertices(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_vec3 original_position;
    henka_vec3 smoothed_position;

    config.application_name = "Henka Smooth Vertices Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Smooth Vertices");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    original_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U)->position;

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_smooth_selected_vertices(
        object, 0.5f) == HENKA_SUCCESS);
    smoothed_position = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U)->position;
    HENKA_TEST_ASSERT_FLOAT_CLOSE(smoothed_position.x, -0.5f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(smoothed_position.z, -0.5f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
        original_position.x,
        0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SMOOTH_VERTICES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
        original_position.x,
        0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SMOOTH_VERTICES) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), 1U)->position.x,
        -0.5f,
        0.0001f);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));

    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_vertex_batch_extrude(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[8];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Vertex Batch Extrude Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Vertex Batch Extrude");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(
        source, 3U, 1U, vertices, sizeof(vertices) / sizeof(vertices[0])) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, vertices[0U], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, vertices[3U], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.faces == before.faces + 4U && after.edges > before.edges &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_authoring_shading_boundaries(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id vertices[8];
    const henka_authoring_face* face;
    const henka_authoring_edge* edge;
    henka_authoring_edge_id shading_edge_id;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Authoring Shading Boundary Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Shading Boundary");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(
        source, 3U, 1U, vertices, sizeof(vertices) / sizeof(vertices[0])) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(face != NULL && face->smooth);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_faces_smoothing(object, false) == HENKA_SUCCESS);
    face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(face != NULL && !face->smooth);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(face != NULL && face->smooth);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(face != NULL && !face->smooth);

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(face != NULL);
    shading_edge_id = face->edges[0];
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, shading_edge_id, false) == HENKA_SUCCESS);
    edge = henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), shading_edge_id);
    HENKA_TEST_ASSERT(edge != NULL && !edge->hard);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_selected_edges_hard(object, true) == HENKA_SUCCESS);
    edge = henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), shading_edge_id);
    HENKA_TEST_ASSERT(edge != NULL && edge->hard);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    edge = henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), shading_edge_id);
    HENKA_TEST_ASSERT(edge != NULL && !edge->hard);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    edge = henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), shading_edge_id);
    HENKA_TEST_ASSERT(edge != NULL && edge->hard);

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_authoring_loose_edge_split(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {12U, 12U, 4U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id third = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id fourth = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id second_source_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id selected_edges[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Loose Edge Split Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Loose Edge Split");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 4U,
        &first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 4U,
        &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 2.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 4U,
        &third) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 2.0f, 0.0f}, (henka_vec2){1.0f, 1.0f}, 4U,
        &fourth) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, first, second, true, &source_edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_seam(source, source_edge, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, third, fourth, true, &second_source_edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_seam(source, second_source_edge, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, source_edge, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, second_source_edge, true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_split_selected_loose_edge(object) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 2U &&
        after.edges == before.edges + 2U && after.faces == before.faces &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), source_edge) == NULL &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), second_source_edge) == NULL &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_edges[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 1U, &selected_edges[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 2U, &selected_edges[2]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 3U, &selected_edges[3]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selected_edges[0] < selected_edges[1] &&
        selected_edges[1] < selected_edges[2] && selected_edges[2] < selected_edges[3] &&
        henka_authoring_mesh_get_edge_face_count(
            sandbox3d_authoring_object_get_mesh(object), selected_edges[0]) == 0U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), selected_edges[0])->hard &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), selected_edges[1])->hard &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), selected_edges[2])->hard &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), selected_edges[3])->hard &&
        henka_authoring_mesh_edge_is_seam(
            sandbox3d_authoring_object_get_mesh(object), selected_edges[0]) &&
        henka_authoring_mesh_edge_is_seam(
            sandbox3d_authoring_object_get_mesh(object), selected_edges[1]) &&
        henka_authoring_mesh_edge_is_seam(
            sandbox3d_authoring_object_get_mesh(object), selected_edges[2]) &&
        henka_authoring_mesh_edge_is_seam(
            sandbox3d_authoring_object_get_mesh(object), selected_edges[3]));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == selected_edges[0]);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), source_edge) != NULL &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), second_source_edge) != NULL &&
        sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices &&
        sandbox3d_authoring_object_get_selected_component_count(object) == 4U);

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_authoring_face_edge_split(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {8U, 8U, 4U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id vertices[4];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id replacement_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    const henka_authoring_face* face;
    const henka_authoring_vertex* split_vertex;
    henka_result split_result;

    config.application_name = "Henka Face Edge Split Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Face Edge Split");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 6U,
        &vertices[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 6U,
        &vertices[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 2.0f, 0.0f}, (henka_vec2){1.0f, 1.0f}, 6U,
        &vertices[2]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 2.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 6U,
        &vertices[3]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, vertices, 4U, 9U, true, &face_id) == HENKA_SUCCESS);
    face = henka_authoring_mesh_get_face(source, face_id);
    HENKA_TEST_ASSERT(face != NULL);
    source_edge = face->edges[0];
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_hard(source, source_edge, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_seam(source, source_edge, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, source_edge, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    split_result = sandbox3d_authoring_object_split_selected_edge(object, 0.25f);
    HENKA_TEST_ASSERT(split_result == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U &&
        after.edges == before.edges + 1U && after.faces == before.faces &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), source_edge) == NULL &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &replacement_edges[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 1U, &replacement_edges[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(replacement_edges[0] < replacement_edges[1]);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), replacement_edges[0])->hard &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), replacement_edges[1])->hard &&
        henka_authoring_mesh_edge_is_seam(
            sandbox3d_authoring_object_get_mesh(object), replacement_edges[0]) &&
        henka_authoring_mesh_edge_is_seam(
            sandbox3d_authoring_object_get_mesh(object), replacement_edges[1]));
    split_vertex = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 5U);
    HENKA_TEST_ASSERT(split_vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(split_vertex->position.x, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(split_vertex->position.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(split_vertex->uv.x, 0.25f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(split_vertex->uv.y, 0.0f, 0.0001f);
    face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_id);
    HENKA_TEST_ASSERT(face != NULL && face->corner_count == 5U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), source_edge) != NULL &&
        henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices &&
        sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices &&
        sandbox3d_authoring_object_get_selected_component_count(object) == 2U);

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_face_edge_split(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {8U, 8U, 4U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[4];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts preview_counts;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Face Edge Split Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Face Edge Split Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U,
        &vertices[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U,
        &vertices[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 2.0f, 0.0f}, (henka_vec2){1.0f, 1.0f}, 0U,
        &vertices[2]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 2.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 0U,
        &vertices[3]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, vertices, 4U, 0U, true, &face_id) == HENKA_SUCCESS);
    source_edge = henka_authoring_mesh_get_face(source, face_id)->edges[0];
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, source_edge, false) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SPLIT_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    preview_counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(preview_counts.vertices == before.vertices &&
        preview_counts.edges == before.edges && preview_counts.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SPLIT_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.25", 4U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U &&
        after.edges == before.edges + 1U && after.faces == before.faces &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_authoring_face_edge_chain_split(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {24U, 32U, 16U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts undo_counts;
    henka_entity entity = HENKA_INVALID_ENTITY;
    const henka_authoring_face* face;

    config.application_name = "Henka Boundary Edge Chain Split Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Boundary Edge Chain Split");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    {
        const henka_vec3 positions[8] = {
            {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
            {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
            {4.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f},
            {6.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
        for (size_t index = 0U; index < 8U; ++index)
        {
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
                source, positions[index], (henka_vec2){0.0f, 0.0f}, 2U,
                &vertices[index]) == HENKA_SUCCESS);
        }
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2], vertices[3]},
        4U, 3U, true, &face_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, (henka_authoring_vertex_id[]){vertices[4], vertices[5], vertices[6], vertices[7]},
        4U, 4U, false, &face_ids[1]) == HENKA_SUCCESS);
    face = henka_authoring_mesh_get_face(source, face_ids[0]);
    HENKA_TEST_ASSERT(face != NULL);
    edge_ids[0] = face->edges[0];
    edge_ids[1] = face->edges[1];
    face = henka_authoring_mesh_get_face(source, face_ids[1]);
    HENKA_TEST_ASSERT(face != NULL);
    edge_ids[2] = face->edges[0];
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[2], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_split_selected_edge(object, 0.5f) ==
        HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    face = henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), face_ids[1]);
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 3U &&
        after.edges == before.edges + 3U && after.faces == before.faces &&
        face != NULL && face->corner_count == 5U &&
        henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), face_ids[0]) != NULL &&
        henka_authoring_mesh_get_face(
            sandbox3d_authoring_object_get_mesh(object), face_ids[0])->corner_count == 6U &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), edge_ids[0]) == NULL &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), edge_ids[1]) == NULL &&
        henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object), edge_ids[2]) == NULL &&
        sandbox3d_authoring_object_get_selected_component_count(object) == 6U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    undo_counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(memcmp(&before, &undo_counts, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_face_edge_batch_split(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f},
        {6.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    const henka_vec2 uvs[8] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f},
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts preview_counts;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;
    size_t index;

    config.application_name = "Henka Face Edge Batch Split Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Face Edge Batch Split Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, positions[index], uvs[index], 2U, &vertices[index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2], vertices[3]},
        4U, 7U, true, &faces[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, (henka_authoring_vertex_id[]){vertices[4], vertices[5], vertices[6], vertices[7]},
        4U, 9U, false, &faces[1]) == HENKA_SUCCESS);
    edge_ids[0] = henka_authoring_mesh_get_face(source, faces[0])->edges[0];
    edge_ids[1] = henka_authoring_mesh_get_face(source, faces[0])->edges[1];
    edge_ids[2] = henka_authoring_mesh_get_face(source, faces[1])->edges[0];
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[1], true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[2], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 3U);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_SPLIT_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    preview_counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(preview_counts.vertices == before.vertices &&
        preview_counts.edges == before.edges && preview_counts.faces == before.faces);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_begin(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_append(
        &session, "0.5", 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_numeric_commit(&session) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 3U &&
        after.edges == before.edges + 3U && after.faces == before.faces &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)) &&
        sandbox3d_authoring_object_get_selected_component_count(object) == 6U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == before.vertices);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object)).vertices == after.vertices);

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_authoring_loose_edge_split_persistence(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {8U, 8U, 4U, 8U};
    const char* path = "build/test_tmp/authoring_loose_edge_split.hams";
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts counts;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_mesh* render_mesh = NULL;
    const henka_authoring_mesh* loaded_mesh;
    const henka_authoring_vertex* midpoint;

    config.application_name = "Henka Loose Edge Split Persistence Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Loose Edge Split Persistence");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 4U,
        &first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 4U,
        &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, first, second, true, &source_edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_seam(
        source, source_edge, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, source_edge, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_split_selected_loose_edge(
        object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_edges[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 1U, &selected_edges[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(object, path) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), source_edge) != NULL);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(object, path) == HENKA_SUCCESS);

    loaded_mesh = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(loaded_mesh != NULL && henka_authoring_mesh_validate(loaded_mesh));
    counts = henka_authoring_mesh_get_counts(loaded_mesh);
    HENKA_TEST_ASSERT(counts.vertices == 3U && counts.edges == 2U && counts.faces == 0U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(loaded_mesh, source_edge) == NULL);
    midpoint = henka_authoring_mesh_get_vertex(loaded_mesh, 3U);
    HENKA_TEST_ASSERT(midpoint != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(midpoint->position.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(midpoint->uv.x, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(loaded_mesh, selected_edges[0]) != NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(loaded_mesh, selected_edges[1]) != NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(loaded_mesh, selected_edges[0])->hard);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(loaded_mesh, selected_edges[1])->hard);
    HENKA_TEST_ASSERT(henka_authoring_mesh_edge_is_seam(loaded_mesh, selected_edges[0]));
    HENKA_TEST_ASSERT(henka_authoring_mesh_edge_is_seam(loaded_mesh, selected_edges[1]));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render_mesh != NULL);

    remove(path);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_authoring_face_edge_split_persistence(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {16U, 16U, 8U, 8U};
    const char* path = "build/test_tmp/authoring_face_edge_split.hams";
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id vertices[4];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id replacement_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts counts;
    henka_entity entity = HENKA_INVALID_ENTITY;
    const henka_authoring_mesh* loaded_mesh;
    const henka_authoring_face* loaded_face;
    const henka_authoring_vertex* split_vertex;

    config.application_name = "Henka Face Edge Split Persistence Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Face Edge Split Persistence");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 6U,
        &vertices[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 6U,
        &vertices[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){2.0f, 2.0f, 0.0f}, (henka_vec2){1.0f, 1.0f}, 6U,
        &vertices[2]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 2.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 6U,
        &vertices[3]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, vertices, 4U, 9U, false, &face_id) == HENKA_SUCCESS);
    source_edge = henka_authoring_mesh_get_face(source, face_id)->edges[0];
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_hard(source, source_edge, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_edge_seam(source, source_edge, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, source_edge, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_split_selected_edge(object, 0.25f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &replacement_edges[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 1U, &replacement_edges[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(object, path) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), source_edge) != NULL);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(object, path) == HENKA_SUCCESS);

    loaded_mesh = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(loaded_mesh != NULL && henka_authoring_mesh_validate(loaded_mesh));
    counts = henka_authoring_mesh_get_counts(loaded_mesh);
    HENKA_TEST_ASSERT(counts.vertices == 5U && counts.edges == 5U && counts.faces == 1U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(loaded_mesh, source_edge) == NULL);
    split_vertex = henka_authoring_mesh_get_vertex(loaded_mesh, 5U);
    HENKA_TEST_ASSERT(split_vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(split_vertex->position.x, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(split_vertex->uv.x, 0.25f, 0.0001f);
    loaded_face = henka_authoring_mesh_get_face(loaded_mesh, face_id);
    HENKA_TEST_ASSERT(loaded_face != NULL && loaded_face->corner_count == 5U &&
        loaded_face->material_region == 9U && !loaded_face->smooth);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(loaded_mesh, replacement_edges[0])->hard);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(loaded_mesh, replacement_edges[1])->hard);
    HENKA_TEST_ASSERT(henka_authoring_mesh_edge_is_seam(loaded_mesh, replacement_edges[0]));
    HENKA_TEST_ASSERT(henka_authoring_mesh_edge_is_seam(loaded_mesh, replacement_edges[1]));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);

    remove(path);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_loose_components(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    uint32_t vertex_id;
    uint32_t edge_id;

    config.application_name = "Henka Loose Component Operator Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Loose Component Operator");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_plane(
        &desc, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    source = NULL;
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_ADD_LOOSE_VERTEX) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_loose_vertex(
        &session, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){0.5f, 0.0f}, 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices && after.edges == before.edges);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_ADD_LOOSE_VERTEX) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_loose_vertex(
        &session, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){0.5f, 0.0f}, 3U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    vertex_id = sandbox3d_modeling_operator_get_created_component_id(&session);
    HENKA_TEST_ASSERT(vertex_id != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U && after.edges == before.edges);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_ADD_LOOSE_EDGE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_loose_edge(
        &session, 1U, 3U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.0f, false, false) == HENKA_SUCCESS);
    edge_id = sandbox3d_modeling_operator_get_created_component_id(&session);
    HENKA_TEST_ASSERT(edge_id != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    {
        const henka_authoring_edge* loose_edge = henka_authoring_mesh_get_edge(
            sandbox3d_authoring_object_get_mesh(object),
            (henka_authoring_edge_id)edge_id);
        HENKA_TEST_ASSERT(loose_edge != NULL && loose_edge->face_count == 0U &&
            loose_edge->vertices[0] == 1U && loose_edge->vertices[1] == 3U);
    }
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 1U && after.edges == before.edges + 1U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(
        sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_modeling_operator_loose_edge_batch_extrude(void)
{
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {16U, 16U, 8U, 16U};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_operator_session session = {0};
    henka_authoring_vertex_id vertices[4];
    henka_authoring_edge_id edge_ids[2];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_entity entity = HENKA_INVALID_ENTITY;

    config.application_name = "Henka Loose Edge Batch Extrude Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Loose Edge Batch Extrude");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 4U,
        &vertices[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 4U,
        &vertices[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 1.0f}, (henka_vec2){0.0f, 1.0f}, 4U,
        &vertices[2]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){1.0f, 0.0f, 1.0f}, (henka_vec2){1.0f, 1.0f}, 4U,
        &vertices[3]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, vertices[0], vertices[1], true, &edge_ids[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, vertices[2], vertices[3], true, &edge_ids[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 4U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, edge_ids[1], true) == HENKA_SUCCESS);
    before = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_cancel(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices &&
        after.edges == before.edges && after.faces == before.faces);

    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(
        &session, object, SANDBOX3D_MODELING_OPERATOR_EXTRUDE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(
        &session, SANDBOX3D_MODELING_OPERATOR_AXIS_Y) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(
        &session, 0.5f, false, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session) == HENKA_SUCCESS);
    after = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));
    HENKA_TEST_ASSERT(after.vertices == before.vertices + 4U &&
        after.edges == before.edges + 6U && after.faces == before.faces + 2U &&
        henka_authoring_mesh_validate(
            sandbox3d_authoring_object_get_mesh(object)));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_id) == HENKA_SUCCESS &&
            (selected_id == edge_ids[0] || selected_id == edge_ids[1]));
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, 1U, &selected_id) == HENKA_SUCCESS &&
            (selected_id == edge_ids[0] || selected_id == edge_ids[1]));
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    sandbox3d_modeling_operator_reset(&session);
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}


static void henka_test_sandbox3d_object_authoring_high_logical_id_selection(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh_desc desc = {9U, 12U, 4U, 4U};
    henka_authoring_vertex_id vertices[9] = {0};
    henka_authoring_vertex_id high_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id high_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id stable_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id high_face_id = HENKA_AUTHORING_INVALID_ID;
    uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
    size_t physical_slot = SIZE_MAX;
    henka_entity entity;
    size_t index;

    config.application_name = "Henka High Logical ID Selection Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "High Logical ID Selection");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);

    for (index = 0U; index < 9U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source,
            (henka_vec3){(float)(index % 3U), (float)(index / 3U), 0.0f},
            (henka_vec2){0.0f, 0.0f},
            0U,
            &vertices[index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source,
        (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[3]},
        3U,
        0U,
        true,
        &stable_face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source,
        (henka_authoring_vertex_id[]){vertices[4], vertices[5], vertices[7]},
        3U,
        0U,
        true,
        &high_face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, vertices[6], vertices[8], false, &high_edge_id) == HENKA_SUCCESS);

    for (index = 0U; index < 8U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_remove_edge(
            source, high_edge_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
            source, vertices[6], vertices[8], false, &high_edge_id) == HENKA_SUCCESS);
    }
    for (index = 0U; index < 64U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_remove_face(
            source, high_face_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source,
            (henka_authoring_vertex_id[]){vertices[4], vertices[5], vertices[7]},
            3U,
            0U,
            true,
            &high_face_id) == HENKA_SUCCESS);
    }
    high_vertex_id = vertices[2];
    for (index = 0U; index < 4U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_remove_vertex(
            source, high_vertex_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source,
            (henka_vec3){2.0f, 2.0f, (float)index + 1.0f},
            (henka_vec2){0.0f, 0.0f},
            0U,
            &high_vertex_id) == HENKA_SUCCESS);
    }

    HENKA_TEST_ASSERT(high_vertex_id > desc.max_vertices);
    HENKA_TEST_ASSERT(high_edge_id > desc.max_edges);
    HENKA_TEST_ASSERT(high_face_id > desc.max_faces);
    HENKA_TEST_ASSERT(high_face_id / 64U >= 1U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_slot(
        source, high_vertex_id, &physical_slot) == HENKA_SUCCESS &&
        physical_slot < desc.max_vertices);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge_slot(
        source, high_edge_id, &physical_slot) == HENKA_SUCCESS &&
        physical_slot < desc.max_edges);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_slot(
        source, high_face_id, &physical_slot) == HENKA_SUCCESS &&
        physical_slot < desc.max_faces);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(source, stable_face_id) != NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, high_vertex_id, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_id) == HENKA_SUCCESS &&
        selected_id == high_vertex_id);
    {
        const henka_authoring_vertex* before_vertex =
            henka_authoring_mesh_get_vertex(
                sandbox3d_authoring_object_get_mesh(object), high_vertex_id);
        henka_vec3 before_position;
        const henka_authoring_vertex* after_vertex;
        HENKA_TEST_ASSERT(before_vertex != NULL);
        before_position = before_vertex->position;
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_proportional_move_selected_components(
                object, (henka_vec3){0.0f, 0.0f, 0.25f}, 0U) == HENKA_SUCCESS);
        after_vertex = henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object), high_vertex_id);
        HENKA_TEST_ASSERT(after_vertex != NULL);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            after_vertex->position.z, before_position.z + 0.25f, 0.0001f);
    }

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, high_edge_id, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_id) == HENKA_SUCCESS &&
        selected_id == high_edge_id);

    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, high_face_id, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_id) == HENKA_SUCCESS &&
        selected_id == high_face_id);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_select_all_components(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_component_count(object) == 2U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 0U, &selected_id) == HENKA_SUCCESS &&
        selected_id == stable_face_id);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
        object, 1U, &selected_id) == HENKA_SUCCESS &&
        selected_id == high_face_id);
    {
        const uint32_t high_face_selection[] = {high_face_id};
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_replace_component_selection(
            object, high_face_selection, 1U, high_face_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_id) == HENKA_SUCCESS &&
            selected_id == high_face_id);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_invert_component_selection(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_id) == HENKA_SUCCESS &&
            selected_id == stable_face_id);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_invert_component_selection(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_id) == HENKA_SUCCESS &&
            selected_id == high_face_id);
    }

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}


static void henka_test_sandbox3d_object_authoring_scalable_selection(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh_desc desc = {256U, 256U, 128U, 8U};
    henka_authoring_vertex_id vertices[3];
    henka_authoring_face_id face_id;
    henka_entity entity;
    size_t face_index;
    size_t ordinal;

    config.application_name = "Henka Scalable Selection Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Scalable Selection");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);

    for (face_index = 0U; face_index < 70U; ++face_index)
    {
        const float x = (float)face_index * 2.0f;
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, (henka_vec3){x, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U, &vertices[0]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, (henka_vec3){x + 0.5f, 1.0f, 0.0f}, (henka_vec2){0.5f, 1.0f}, 0U, &vertices[1]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source, (henka_vec3){x + 1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U, &vertices[2]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, vertices, 3U, 0U, true, &face_id) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);

    for (face_index = 70U; face_index > 0U; --face_index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, (uint32_t)face_index, true) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 70U);
    for (ordinal = 0U; ordinal < 70U; ++ordinal)
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, ordinal, &selected_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected_id == ordinal + 1U);
    }
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    for (face_index = 210U; face_index > 0U; --face_index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, (uint32_t)face_index, true) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 210U);
    for (ordinal = 0U; ordinal < 210U; ++ordinal)
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, ordinal, &selected_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected_id == ordinal + 1U);
    }
    sandbox3d_authoring_object_clear_component_selection(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    for (face_index = 210U; face_index > 0U; --face_index)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, (uint32_t)face_index, true) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 210U);
    for (ordinal = 0U; ordinal < 210U; ++ordinal)
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, ordinal, &selected_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected_id == ordinal + 1U);
    }
    sandbox3d_authoring_object_clear_component_selection(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 0U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, 1U, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_edge_ring(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    {
        uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
            object, 0U, &selected_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected_id == 1U);
    }

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_object_authoring_connected_scalable_selection(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh_desc desc = {128U, 256U, 128U, 8U};
    henka_authoring_vertex_id vertices[100];
    henka_authoring_mesh_counts counts;
    henka_entity entity;
    const sandbox3d_authoring_selection_mode modes[] = {
        SANDBOX3D_AUTHORING_SELECTION_VERTEX,
        SANDBOX3D_AUTHORING_SELECTION_EDGE,
        SANDBOX3D_AUTHORING_SELECTION_FACE};
    const size_t expected_counts[] = {100U, 180U, 81U};
    size_t mode_index;

    config.application_name = "Henka Connected Scalable Selection Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Connected Scalable Selection");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 9U, 9U, vertices, 100U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
    counts = henka_authoring_mesh_get_counts(source);
    HENKA_TEST_ASSERT(counts.vertices == 100U);
    HENKA_TEST_ASSERT(counts.edges == 180U);
    HENKA_TEST_ASSERT(counts.faces == 81U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
        engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);

    for (mode_index = 0U; mode_index < sizeof(modes) / sizeof(modes[0]); ++mode_index)
    {
        size_t selected_index;
        uint32_t previous_id = 0U;

        sandbox3d_authoring_object_set_selection_mode(object, modes[mode_index]);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
            object, 1U, false) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_connected_components(
            object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) ==
            expected_counts[mode_index]);
        for (selected_index = 0U;
             selected_index < expected_counts[mode_index];
             ++selected_index)
        {
            uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
                object, selected_index, &selected_id) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(selected_id > previous_id);
            previous_id = selected_id;
        }

        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_none_components(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_all_components(object) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) ==
            expected_counts[mode_index]);
        previous_id = 0U;
        for (selected_index = 0U;
             selected_index < expected_counts[mode_index];
             ++selected_index)
        {
            uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
                object, selected_index, &selected_id) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(selected_id > previous_id);
            previous_id = selected_id;
        }
    }

    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

/* HENKA_T2B_QUAD_WORKFLOW_TEST_V1 */
static void henka_test_sandbox3d_object_authoring_quad_recovery_workflow(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_mesh* previous_mesh = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_entity entity;
    henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_vertex_id vertices[4];
    henka_authoring_vertex_id first[3];
    henka_authoring_vertex_id second[3];
    henka_authoring_face_id face_id;
    henka_authoring_mesh_counts counts;
    size_t recovered = 0U;

    config.application_name = "Henka Quad Recovery Workflow Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;

    HENKA_TEST_ASSERT(
        henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_scene_create(&scene) == HENKA_SUCCESS);

    entity = henka_scene_create_entity_named(
        scene,
        "Quad Recovery Object");

    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);

    HENKA_TEST_ASSERT(
        henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_scene_set_entity_mesh(
            scene,
            entity,
            previous_mesh) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_authoring_mesh_create(
            &desc,
            &source) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_authoring_mesh_add_vertex(
            source,
            (henka_vec3){-1.0f, 0.0f, -1.0f},
            (henka_vec2){0.0f, 0.0f},
            0U,
            &vertices[0]) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_authoring_mesh_add_vertex(
            source,
            (henka_vec3){1.0f, 0.0f, -1.0f},
            (henka_vec2){1.0f, 0.0f},
            0U,
            &vertices[1]) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_authoring_mesh_add_vertex(
            source,
            (henka_vec3){1.0f, 0.0f, 1.0f},
            (henka_vec2){1.0f, 1.0f},
            0U,
            &vertices[2]) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_authoring_mesh_add_vertex(
            source,
            (henka_vec3){-1.0f, 0.0f, 1.0f},
            (henka_vec2){0.0f, 1.0f},
            0U,
            &vertices[3]) == HENKA_SUCCESS);

    first[0] = vertices[0];
    first[1] = vertices[1];
    first[2] = vertices[2];

    second[0] = vertices[0];
    second[1] = vertices[2];
    second[2] = vertices[3];

    HENKA_TEST_ASSERT(
        henka_authoring_mesh_add_face(
            source,
            first,
            3U,
            0U,
            true,
            &face_id) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_authoring_mesh_add_face(
            source,
            second,
            3U,
            0U,
            true,
            &face_id) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_create_from_mesh(
            engine,
            scene,
            entity,
            source,
            8U,
            &object) == HENKA_SUCCESS);

    /* The square has no strict gain. Preview must leave its owner alone. */
    const henka_authoring_modifier regional={.type=HENKA_AUTHORING_MODIFIER_RETRIANGULATE,.enabled=true};
    size_t flips=0;
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_all_components(object)==HENKA_SUCCESS);
    const uint64_t original_revision=sandbox3d_authoring_object_get_geometry_revision(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_retopology_region(object,&regional,&flips)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!flips && !sandbox3d_authoring_object_has_preview(object) &&
        sandbox3d_authoring_object_get_geometry_revision(object)==original_revision);
    const henka_authoring_modifier join={.enabled=true,.type=HENKA_AUTHORING_MODIFIER_RECOVER_QUADS,.amount=1.1f};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_retopology_region(object,&join,&flips)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(flips==1 && henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_display_mesh(object)).faces==1);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==original_revision &&
        sandbox3d_authoring_object_get_selected_component_count(object)==2);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_retopology_region(object,&join,&flips)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==1);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==2);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==1);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    henka_authoring_mesh* patch=NULL;
    HENKA_TEST_ASSERT(henka_authoring_mesh_clone(source,&patch)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_vertex_position(patch,vertices[3],(henka_vec3){-1,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_face_corner_uv(patch,face_id,2,(henka_vec2){0,0.5f})==HENKA_SUCCESS);
    const uint32_t old_edge=henka_authoring_mesh_get_face(patch,face_id)->edges[0];
    sandbox3d_authoring_object* region=NULL;
    const henka_entity patch_entity=henka_scene_create_entity_named(scene,"Region preview");
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(engine,scene,patch_entity,patch,8,&region)==HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(region,SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_all_components(region)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0);
    const henka_result rejected=sandbox3d_authoring_object_preview_retopology_region(region,&regional,&flips);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(rejected==HENKA_ERROR_OUT_OF_MEMORY && !flips && !sandbox3d_authoring_object_has_preview(region));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_retopology_region(region,&regional,&flips)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(flips==1 && sandbox3d_authoring_object_has_region_preview(region));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(sandbox3d_authoring_object_get_mesh(region),old_edge));
    HENKA_TEST_ASSERT(!henka_authoring_mesh_get_edge(sandbox3d_authoring_object_get_display_mesh(region),old_edge));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(region)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_region_preview(region));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_retopology_region(region,&regional,&flips)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(region)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_region_preview(region));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(region)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(sandbox3d_authoring_object_get_mesh(region),old_edge));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(region)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_authoring_mesh_get_edge(sandbox3d_authoring_object_get_mesh(region),old_edge));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(region)==2);
    char region_path[160];
    FILE* reservation = henka_test_reserve_authoring_fixture(
        "henka_selected_retopology", "hams", region_path, sizeof(region_path));
    HENKA_TEST_ASSERT(reservation!=NULL);
    HENKA_TEST_ASSERT(fclose(reservation)==0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(region,region_path)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(region)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(region,region_path)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(remove(region_path)==0);
    const henka_authoring_mesh* reopened=sandbox3d_authoring_object_get_mesh(region);
    const henka_authoring_face* restored_pair=henka_authoring_mesh_get_face(reopened,face_id);
    HENKA_TEST_ASSERT(restored_pair && restored_pair->corner_count==3);
    size_t endpoints=0;
    for (size_t k=0;k<3;++k)
        if (restored_pair->vertices[k]==vertices[1] || restored_pair->vertices[k]==vertices[3]) ++endpoints;
    HENKA_TEST_ASSERT(endpoints==2);
    sandbox3d_authoring_object_destroy(region);
    henka_authoring_mesh_destroy(patch);

    const henka_authoring_modifier retopo[] = {
        {.type=HENKA_AUTHORING_MODIFIER_RETRIANGULATE,.enabled=true},
        {.type=HENKA_AUTHORING_MODIFIER_RECOVER_QUADS,.amount=1.1f,.enabled=true}
    };
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_modifiers(object,retopo,2,NULL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==2);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_display_mesh(object)).faces==1);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==1);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==2);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object)).faces==1);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_recover_quads(
            object,
            0.94f,
            1.10f,
            0.0001f,
            &recovered) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(recovered == 1U);

    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(counts.vertices == 4U);
    HENKA_TEST_ASSERT(counts.edges == 4U);
    HENKA_TEST_ASSERT(counts.faces == 1U);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_selected_component_count(object) == 0U);

    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_undo(object) == HENKA_SUCCESS);

    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(counts.faces == 2U);
    HENKA_TEST_ASSERT(counts.edges == 5U);

    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_redo(object) == HENKA_SUCCESS);

    counts = henka_authoring_mesh_get_counts(
        sandbox3d_authoring_object_get_mesh(object));

    HENKA_TEST_ASSERT(counts.faces == 1U);
    HENKA_TEST_ASSERT(counts.edges == 4U);

    sandbox3d_authoring_object_destroy(object);
    object=NULL;
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_vertex_position(source,vertices[3],
        (henka_vec3){-1.0f,0.25f,0.0f})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_set_face_corner_uv(source,face_id,2U,
        (henka_vec2){0.0f,0.5f})==HENKA_SUCCESS);
    const henka_authoring_edge_id shared=henka_authoring_mesh_get_face(source,face_id)->edges[0];
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(engine,scene,entity,source,8U,&object)==HENKA_SUCCESS);
    const henka_authoring_modifier curved={.type=HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY,
        .enabled=true,.amount=0.167f};
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_modifiers(object,&curved,1,NULL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_authoring_mesh_get_edge(sandbox3d_authoring_object_get_display_mesh(object),shared));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(sandbox3d_authoring_object_get_mesh(object),shared));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_authoring_mesh_get_edge(sandbox3d_authoring_object_get_mesh(object),shared));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(sandbox3d_authoring_object_get_mesh(object),shared));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_authoring_mesh_get_edge(sandbox3d_authoring_object_get_mesh(object),shared));
    sandbox3d_authoring_object_destroy(object);
    henka_authoring_mesh_destroy(source);
    henka_mesh_destroy(previous_mesh);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_selection_repair_failure(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    bool saw_failed_operation = false;
    bool saw_successful_operation_under_failure = false;
    size_t failure_budget;

    config.application_name = "Henka Selection Repair Failure Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);

    for (failure_budget = 0U; failure_budget < 256U; ++failure_budget)
    {
        henka_authoring_mesh* source = NULL;
        henka_authoring_vertex_id vertices[30U];
        sandbox3d_authoring_object* object = NULL;
        henka_entity entity;
        henka_result result;
        henka_authoring_face_id selected_face_before;
        size_t face_id;
        size_t selected_index;

        entity = henka_scene_create_entity_named(scene, "Selection Repair Source");
        HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(henka_authoring_mesh_create(
            &(henka_authoring_mesh_desc){64U, 128U, 32U, 8U}, &source) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_test_make_quad_grid(
            source, 5U, 4U, vertices, sizeof(vertices) / sizeof(vertices[0])) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_from_mesh(
            engine, scene, entity, source, 8U, &object) == HENKA_SUCCESS);
        sandbox3d_authoring_object_set_selection_mode(
            object, SANDBOX3D_AUTHORING_SELECTION_FACE);
        for (face_id = 1U; face_id <= 16U; ++face_id)
        {
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
                object, (uint32_t)face_id, face_id != 1U) == HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(
            sandbox3d_authoring_object_get_selected_component_count(object) == 16U);
        selected_face_before = sandbox3d_authoring_object_get_selected_face(object);

        henka_memory_test_fail_after(failure_budget);
        result = sandbox3d_authoring_object_delete_selected_faces(object);
        henka_memory_test_disable_failures();

        HENKA_TEST_ASSERT(henka_test_selection_is_coherent(object));
        if (result != HENKA_SUCCESS)
        {
            saw_failed_operation = true;
            HENKA_TEST_ASSERT(
                sandbox3d_authoring_object_get_selected_face(object) == selected_face_before);
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(object)).faces == 20U);
            HENKA_TEST_ASSERT(
                sandbox3d_authoring_object_get_selected_component_count(object) == 16U);
            for (selected_index = 0U; selected_index < 16U; ++selected_index)
            {
                uint32_t selected_id = HENKA_AUTHORING_INVALID_ID;
                HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(
                    object, selected_index, &selected_id) == HENKA_SUCCESS &&
                    selected_id == selected_index + 1U);
            }
        }
        else
        {
            saw_successful_operation_under_failure = true;
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(object)).faces == 4U);
        }

        sandbox3d_authoring_object_destroy(object);
        henka_authoring_mesh_destroy(source);
    }

    HENKA_TEST_ASSERT(saw_failed_operation);
    HENKA_TEST_ASSERT(saw_successful_operation_under_failure);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_geometry_revision_exhaustion(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_mesh* previous_mesh = NULL;
    henka_mesh* original_render_mesh = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_entity entity;
    const henka_authoring_mesh* source_mesh;
    const henka_authoring_vertex* source_vertex;
    henka_vec3 original_position;
    const henka_authoring_vertex_id selected_vertex = 1U;

    config.application_name = "Henka Geometry Revision Exhaustion Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Revision Exhaustion");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(
        scene, entity, previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &original_render_mesh) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, selected_vertex, false) == HENKA_SUCCESS);
    source_mesh = sandbox3d_authoring_object_get_mesh(object);
    source_vertex = henka_authoring_mesh_get_vertex(source_mesh, selected_vertex);
    HENKA_TEST_ASSERT(source_vertex != NULL);
    original_position = source_vertex->position;

    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_force_geometry_revision_for_testing(
            object, UINT64_MAX) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_geometry_revision(object) == UINT64_MAX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_selected_components(
        object, (henka_vec3){0.25f, 0.0f, 0.0f}) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(
        sandbox3d_authoring_object_get_geometry_revision(object) == UINT64_MAX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) == source_mesh);
    source_vertex = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), selected_vertex);
    HENKA_TEST_ASSERT(source_vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        source_vertex->position.x, original_position.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        source_vertex->position.y, original_position.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        source_vertex->position.z, original_position.z, 0.0001f);
    {
        henka_mesh* current_render_mesh = NULL;
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
            scene, entity, &current_render_mesh) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(current_render_mesh == original_render_mesh);
    }

    sandbox3d_authoring_object_destroy(object);
    henka_mesh_destroy(previous_mesh);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_publication_revision_boundary(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_mesh* previous_mesh = NULL;
    henka_mesh* original_render_mesh = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_entity entity;
    const henka_authoring_mesh* source_mesh;
    const henka_authoring_vertex* source_vertex;
    henka_vec3 original_position;
    const uint64_t revision_before = UINT64_MAX - 1U;

    config.application_name = "Henka Authoring Publication Boundary Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Publication Boundary");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, entity, previous_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &original_render_mesh) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(
        object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(
        object, 1U, false) == HENKA_SUCCESS);
    source_mesh = sandbox3d_authoring_object_get_mesh(object);
    source_vertex = henka_authoring_mesh_get_vertex(source_mesh, 1U);
    HENKA_TEST_ASSERT(source_vertex != NULL);
    original_position = source_vertex->position;

    scene->render_revision = revision_before;
    scene->content_revision = revision_before;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_selected_components(
        object, (henka_vec3){0.25f, 0.0f, 0.0f}) == HENKA_ERROR_LIMIT);

    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) == source_mesh);
    source_vertex = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object), 1U);
    HENKA_TEST_ASSERT(source_vertex != NULL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        source_vertex->position.x, original_position.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        source_vertex->position.y, original_position.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        source_vertex->position.z, original_position.z, 0.0001f);
    {
        henka_mesh* current_render_mesh = NULL;
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
            scene, entity, &current_render_mesh) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(current_render_mesh == original_render_mesh);
    }
    HENKA_TEST_ASSERT(scene->render_revision == revision_before);
    HENKA_TEST_ASSERT(scene->content_revision == revision_before);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));

    sandbox3d_authoring_object_destroy(object);
    henka_mesh_destroy(previous_mesh);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_revision_capacity_contract(void)
{
    henka_scene* scene = NULL;

    HENKA_TEST_ASSERT(!henka_scene_has_render_revision_capacity(NULL, 1U));
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_scene_has_render_revision_capacity(scene, 0U));
    HENKA_TEST_ASSERT(henka_scene_has_render_revision_capacity(scene, 1U));

    scene->render_revision = UINT64_MAX - 2U;
    scene->content_revision = UINT64_MAX - 2U;
    HENKA_TEST_ASSERT(henka_scene_has_render_revision_capacity(scene, 2U));
    HENKA_TEST_ASSERT(!henka_scene_has_render_revision_capacity(scene, 3U));

    scene->render_revision = UINT64_MAX - 1U;
    HENKA_TEST_ASSERT(henka_scene_has_render_revision_capacity(scene, 1U));
    HENKA_TEST_ASSERT(!henka_scene_has_render_revision_capacity(scene, 2U));

    scene->content_revision = UINT64_MAX;
    HENKA_TEST_ASSERT(!henka_scene_has_render_revision_capacity(scene, 1U));
    scene->render_revision = UINT64_MAX;
    HENKA_TEST_ASSERT(!henka_scene_has_render_revision_capacity(scene, 1U));

    henka_scene_destroy(scene);
}

static void henka_test_sandbox3d_preview_revision_boundary(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_mesh* original_render_mesh = NULL;
    henka_mesh* current_render_mesh = NULL;
    henka_bounds original_bounds;
    henka_bounds current_bounds;
    henka_entity entity;

    config.application_name = "Henka Authoring Preview Boundary Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Preview Boundary");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &original_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        scene, entity, &original_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_clone(
        sandbox3d_authoring_object_get_mesh(object), &candidate) == HENKA_SUCCESS);

    scene->render_revision = UINT64_MAX - 1U;
    scene->content_revision = UINT64_MAX - 1U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_candidate(
        object, candidate) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &current_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(current_render_mesh == original_render_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        scene, entity, &current_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.x, original_bounds.center.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.y, original_bounds.center.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.z, original_bounds.center.z, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.x, original_bounds.extents.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.y, original_bounds.extents.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.z, original_bounds.extents.z, 0.0001f);
    HENKA_TEST_ASSERT(scene->render_revision == UINT64_MAX - 1U);
    HENKA_TEST_ASSERT(scene->content_revision == UINT64_MAX - 1U);

    henka_authoring_mesh_destroy(candidate);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_cancel_preview_revision_boundary(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_mesh* preview_render_mesh = NULL;
    henka_mesh* current_render_mesh = NULL;
    henka_bounds preview_bounds;
    henka_bounds current_bounds;
    henka_entity entity;

    config.application_name = "Henka Authoring Cancel Boundary Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Cancel Boundary");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_clone(
        sandbox3d_authoring_object_get_mesh(object), &candidate) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_candidate(
        object, candidate) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &preview_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        scene, entity, &preview_bounds) == HENKA_SUCCESS);

    scene->render_revision = UINT64_MAX - 1U;
    scene->content_revision = UINT64_MAX - 1U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_has_preview(object));
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &current_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(current_render_mesh == preview_render_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        scene, entity, &current_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.x, preview_bounds.center.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.y, preview_bounds.center.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.z, preview_bounds.center.z, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.x, preview_bounds.extents.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.y, preview_bounds.extents.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.z, preview_bounds.extents.z, 0.0001f);
    HENKA_TEST_ASSERT(scene->render_revision == UINT64_MAX - 1U);
    HENKA_TEST_ASSERT(scene->content_revision == UINT64_MAX - 1U);

    scene->render_revision = 0U;
    scene->content_revision = 0U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_cancel_preview(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_authoring_object_has_preview(object));
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_reload_revision_boundary(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_object* object = NULL;
    const henka_authoring_mesh* original_source;
    henka_mesh* original_render_mesh = NULL;
    henka_mesh* current_render_mesh = NULL;
    henka_bounds original_bounds;
    henka_bounds current_bounds;
    henka_entity entity;
    const char* path = "build/test_tmp/revision_boundary_reload.hams";

    config.application_name = "Henka Authoring Reload Boundary Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Reload Boundary");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 1.0f, 1.0f, 1.0f, NULL, 8U, &object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_save_source(object, path) == HENKA_SUCCESS);
    original_source = sandbox3d_authoring_object_get_mesh(object);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &original_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        scene, entity, &original_bounds) == HENKA_SUCCESS);

    scene->render_revision = UINT64_MAX - 1U;
    scene->content_revision = UINT64_MAX - 1U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_reload_source(
        object, path) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_mesh(object) == original_source);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &current_render_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(current_render_mesh == original_render_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        scene, entity, &current_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.x, original_bounds.center.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.y, original_bounds.center.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.z, original_bounds.center.z, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.x, original_bounds.extents.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.y, original_bounds.extents.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.z, original_bounds.extents.z, 0.0001f);
    HENKA_TEST_ASSERT(scene->render_revision == UINT64_MAX - 1U);
    HENKA_TEST_ASSERT(scene->content_revision == UINT64_MAX - 1U);

    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_create_revision_boundary(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_mesh* original_mesh = NULL;
    henka_mesh* current_mesh = NULL;
    henka_bounds original_bounds = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    henka_bounds current_bounds;
    sandbox3d_authoring_object* object = NULL;
    henka_entity entity;

    config.application_name = "Henka Authoring Create Boundary Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Create Boundary");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine, &original_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(
        scene, entity, original_mesh) == HENKA_SUCCESS);
    original_bounds.center = (henka_vec3){1.0f, 2.0f, 3.0f};
    original_bounds.extents = (henka_vec3){0.5f, 0.75f, 1.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(
        scene, entity, original_bounds) == HENKA_SUCCESS);

    scene->render_revision = UINT64_MAX - 1U;
    scene->content_revision = UINT64_MAX - 1U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(
        engine, scene, entity, 2.0f, 2.0f, 2.0f, NULL, 8U, &object) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(object == NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, entity, &current_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(current_mesh == original_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        scene, entity, &current_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.x, original_bounds.center.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.y, original_bounds.center.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.z, original_bounds.center.z, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.x, original_bounds.extents.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.y, original_bounds.extents.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.z, original_bounds.extents.z, 0.0001f);
    HENKA_TEST_ASSERT(scene->render_revision == UINT64_MAX - 1U);
    HENKA_TEST_ASSERT(scene->content_revision == UINT64_MAX - 1U);

    henka_scene_destroy(scene);
    henka_mesh_destroy(original_mesh);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_expandable_selection_history(void)
{
    const size_t allocations=henka_memory_get_allocation_count();
    henka_engine_config config={0};
    config.application_name="Henka expandable geometry history";
    config.window_width=320;config.window_height=240;
    config.enable_vsync=false;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    sandbox3d_authoring_object* object=NULL;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"History box");
    const henka_authoring_mesh_desc desc={32U,64U,32U,8U};
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_create_box(engine,scene,entity,1,1,1,&desc,0U,&object)==HENKA_SUCCESS);
    henka_authoring_face_id face;
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(sandbox3d_authoring_object_get_mesh(object),0U,&face)==HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,face,false)==HENKA_SUCCESS);
    const henka_authoring_vertex_id vertex=henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object),face)->vertices[0];
    const float start=henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),vertex)->position.y;
    float positions[73];
    positions[0]=start;
    for (size_t i=1U;i<=72U;++i)
    {
        sandbox3d_modeling_operator_session session={0};
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_begin(&session,object,SANDBOX3D_MODELING_OPERATOR_MOVE)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_set_axis(&session,SANDBOX3D_MODELING_OPERATOR_AXIS_Y)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_preview(&session,i%2U?0.03125f:-0.03125f,false,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_operator_commit(&session)==HENKA_SUCCESS);
        positions[i]=henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),vertex)->position.y;
        HENKA_TEST_ASSERT(positions[i]!=positions[i-1U]);
    }
    for (size_t i=72U;i>0U;--i)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object)==face);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),vertex)->position.y==positions[i-1U]);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)!=HENKA_SUCCESS);
    for (size_t i=1U;i<=72U;++i)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object)==face);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(object),vertex)->position.y==positions[i]);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)!=HENKA_SUCCESS);
    sandbox3d_authoring_object_destroy(object);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations);
}

/* Authoring topology changes in one component domain must never leave
 * deleted component IDs selectable when returning to another domain. */
static void henka_test_sandbox3d_selection_mode_lifecycle(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    henka_authoring_vertex_id vertices[9];
    henka_authoring_edge_id removed_edge, surviving_edge;
    henka_authoring_face_id removed_face, surviving_face;
    uint32_t id;
    henka_entity entity;

    config.application_name = "Henka Selection Mode Lifecycle Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source, 2U, 2U, vertices, 9U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[0], vertices[1], &removed_edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(
        source, vertices[7], vertices[8], &surviving_edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(source, 0U, &removed_face) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(source, 3U, &surviving_face) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Selection domains", &entity, &object) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, removed_face, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, surviving_face, true) == HENKA_SUCCESS);
    /* Re-clicking the already-selected Face mode must not shift the active pivot
     * away from the last selected face. Nor may a mode round-trip do so. */
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == surviving_face);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == surviving_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == surviving_face);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, removed_edge, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, surviving_edge, true) == HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object, vertices[0], false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_delete_selected_vertices(object) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge(
        sandbox3d_authoring_object_get_mesh(object), removed_edge) == NULL);
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face(
        sandbox3d_authoring_object_get_mesh(object), removed_face) == NULL);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(object, 0U, &id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(id == surviving_edge);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == surviving_edge);
    sandbox3d_authoring_object_set_selection_mode(object, SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object) == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_at(object, 0U, &id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(id == surviving_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == surviving_face);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == surviving_face);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_concave_notch(void)
{
    const henka_authoring_mesh_desc desc={16U,32U,16U,8U};
    const henka_vec3 positions[]={{-2,-2,0},{2,-2,0},{2,2,0},{1,2,0},
        {1,-1,0},{-1,-1,0},{-1,2,0},{-2,2,0}};
    henka_engine_config config={0};
    config.application_name="Concave opening";
    config.window_width=320;
    config.window_height=240;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    henka_authoring_vertex_id ids[8];
    henka_authoring_face_id face;
    henka_authoring_vertex_id behind[2];
    henka_authoring_edge_id behind_edge;
    sandbox3d_authoring_object* object=NULL;
    henka_entity entity;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    for (size_t i=0;i<8;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,positions[i],
            (henka_vec2){positions[i].x*0.25f+0.5f,positions[i].y*0.25f+0.5f},0,&ids[i])==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,ids,8,0,false,&face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,(henka_vec3){0,0,-1},
        (henka_vec2){0,0},0,&behind[0])==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,(henka_vec3){1.5f,0,-1},
        (henka_vec2){0,0},0,&behind[1])==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(source,behind[0],behind[1],true,&behind_edge)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine,scene,source,"Notched panel",&entity,&object)==HENKA_SUCCESS);
    henka_vec2 uv={-1,-1};
    const size_t live = henka_memory_get_allocation_count();
    const henka_authoring_face_id previous = sandbox3d_authoring_object_get_selected_face(object);
    henka_memory_test_fail_after(0);
    const henka_result failure = sandbox3d_authoring_surface_uv(object,
        (henka_ray){{1.5f,0,5},{0,0,-1}},10,&uv);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failure == HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(uv.x == -1 && uv.y == -1);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_face(object) == previous);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == live);
    HENKA_TEST_ASSERT(sandbox3d_authoring_surface_uv(object,
        (henka_ray){{0,0,5},{0,0,-1}},10,&uv)==HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(sandbox3d_authoring_surface_uv(object,
        (henka_ray){{1.5f,0,5},{0,0,-1}},10,&uv)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(uv.x,0.875f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(uv.y,0.5f,0.0001f);
    henka_authoring_render_vertex vertices[8];
    uint32_t indices[18];
    henka_authoring_render_data render={0};
    render.vertices=vertices;
    render.vertex_capacity=8;
    render.indices=indices;
    render.index_capacity=18;
    HENKA_TEST_ASSERT(henka_authoring_mesh_evaluate(source,&render)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(render.index_count==18 && render.vertex_count==8);
    float area=0;
    for (size_t i=0;i<18;i+=3)
    {
        const henka_vec3 a=vertices[indices[i]].position;
        const henka_vec3 b=vertices[indices[i+1]].position;
        const henka_vec3 c=vertices[indices[i+2]].position;
        const float twice=henka_vec3_cross(henka_vec3_subtract(b,a),henka_vec3_subtract(c,a)).z;
        HENKA_TEST_ASSERT(twice>0);
        area+=twice*0.5f;
    }
    HENKA_TEST_ASSERT_FLOAT_CLOSE(area,10.0f,0.0001f);
    /* A front polygon is present at x=1.5, but not across its notch at x=0.
     * Independently expected coverage must agree in both paths and modes,
     * including when the prepared blocker has a cached non-fan tessellation. */
    const henka_ray open_ray={{0,0,5},{0,0,-1}}, blocked_ray={{1.5f,0,5},{0,0,-1}};
    sandbox3d_authoring_occlusion* prepared=NULL;
    HENKA_TEST_ASSERT(sandbox3d_authoring_occlusion_prepare(object,&prepared)==HENKA_SUCCESS && prepared);
    for (size_t mode=0; mode<2; ++mode)
    {
        const uint32_t open_id=mode?behind_edge:behind[0];
        const uint32_t blocked_id=mode?behind_edge:behind[1];
        sandbox3d_authoring_object_set_selection_mode(object,mode?
            SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        for (size_t fast=0; fast<2; ++fast)
        {
            const sandbox3d_authoring_occlusion* index=fast?prepared:NULL;
            bool occluded;
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_prepared_self_occlusion(
                object,index,open_ray,open_id,6,&occluded)==HENKA_SUCCESS && !occluded);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_prepared_self_occlusion(
                object,index,blocked_ray,blocked_id,6,&occluded)==HENKA_SUCCESS && occluded);
        }
    }
    sandbox3d_authoring_occlusion_destroy(prepared);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    henka_camera camera=henka_camera_create_perspective(1,1,0.1f,100);
    camera.position=(henka_vec3){0,0,5};
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    sandbox3d_modeling_selection_session session={0};
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_begin(&session,(henka_vec2){0,0},240,240,
        SANDBOX3D_MODELING_SELECTION_REPLACE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_update(&session,(henka_vec2){239,239},5)==HENKA_SUCCESS);
    size_t selected=0;
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
        (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1);
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);

    const henka_authoring_mesh_desc wide = {128,192,64,48};
    source = NULL;
    object = NULL;
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_cylinder(&wide,1,1,48,&source)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine,scene,source,"Wide cap",&entity,&object)==HENKA_SUCCESS);
    size_t caps = 0;
    for (size_t i = 0; i < 50; ++i)
    {
        const henka_authoring_vertex_id* loop = NULL;
        size_t count = 0;
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(source,i,&face)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_face_loop(object,face,&loop,&count)==HENKA_SUCCESS);
        const henka_authoring_face* cap = henka_authoring_mesh_get_face(source,face);
        HENKA_TEST_ASSERT(count == cap->corner_count);
        if (count == 48)
        {
            ++caps;
            HENKA_TEST_ASSERT(memcmp(loop,cap->vertices,count*sizeof(*loop))==0);
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_face_ordered_corners(
                object,face,ids,8,&count)==HENKA_ERROR_INVALID_ARGUMENT && count==0);
        }
    }
    HENKA_TEST_ASSERT(caps==2);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,face,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_connected_components(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object)==50U);
    const uint64_t revision = sandbox3d_authoring_object_get_geometry_revision(object);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_rotate_selected_components(
        object,(henka_vec3){0,1,0},0.1f,SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL,
        SANDBOX3D_AUTHORING_ORIENTATION_LOCAL)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_geometry_revision(object)==revision);
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_sandbox3d_collinear_face_box_selection(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    const henka_vec3 positions[5] = {
        {-1.0f,-1.0f,0.0f}, {0.0f,-1.0f,0.0f}, {1.0f,-1.0f,0.0f},
        {1.0f,1.0f,0.0f}, {-1.0f,1.0f,0.0f}};
    henka_authoring_vertex_id vertices[5];
    henka_authoring_face_id face;
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_authoring_mesh* source = NULL;
    sandbox3d_authoring_object* object = NULL;
    sandbox3d_modeling_selection_session session = {0};
    henka_camera camera = henka_camera_create_perspective(1.0f, 1.0f, 0.1f, 100.0f);
    henka_transform transform = henka_transform_identity();
    henka_vec3 normal;
    henka_entity entity;
    size_t selected;
    uint32_t picked;

    config.application_name = "Henka Collinear Face Box Selection";
    config.asset_base_path = ".";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    for (size_t i = 0; i < 5; ++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source, positions[i],
            (henka_vec2){0,0}, 0U, &vertices[i]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source, vertices, 5U, 0U, true, &face) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
    HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_normal(source, face, &normal) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(normal.z > 0.9f);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(
        engine, scene, source, "Collinear polygon", &entity, &object) == HENKA_SUCCESS);
    camera.position = (henka_vec3){0,0,5};
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_find_component(object,
        (henka_ray){{0,0,5},{0,0,-1}}, 100.0f, &picked) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(picked == face);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_begin(&session,(henka_vec2){1,1},240,240,
        SANDBOX3D_MODELING_SELECTION_REPLACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_update(&session,(henka_vec2){239,239},5) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
        (henka_viewport){0,0,240,240},object,&selected) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selected == 1U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object) == face);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,true,&camera,scene,
        (henka_viewport){0,0,240,240},object,&selected) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selected == 1U);
    {
        const henka_entity blocker=henka_scene_create_entity_named(scene,"Opaque foreground");
        henka_mesh* cube=NULL,*hole_mesh=NULL;
        henka_shader* shader=NULL;
        henka_material material=henka_material_default();
        henka_transform block_transform=henka_transform_identity();
        const henka_ray center={{0,0,5},{0,0,-1}};
        HENKA_TEST_ASSERT(blocker!=HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
            "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)==HENKA_SUCCESS);
        material.shader=shader;
        HENKA_TEST_ASSERT(henka_mesh_create_cube(engine,&cube)==HENKA_SUCCESS);
        block_transform.position=(henka_vec3){0,0,2};
        block_transform.scale=(henka_vec3){2,2,0.5f};
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,blocker,block_transform)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene,blocker,cube)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,blocker,material)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene,blocker,
            (henka_bounds){{0,0,0},{.5f,.5f,.5f}})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==0U);
        uint32_t hovered=HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,center,100.0f,false,&hovered)==HENKA_ERROR_UNKNOWN &&
            hovered==HENKA_AUTHORING_INVALID_ID);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object)==0U);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,center,100.0f,true,&hovered)==HENKA_SUCCESS && hovered==face);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object)==0U);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,center,100.0f,false,false)==HENKA_ERROR_UNKNOWN);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object)==0U);
        henka_vec3 brush_hit={8,9,10};
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_surface_point(object,center,100.0f,&brush_hit)==HENKA_ERROR_UNKNOWN);
        HENKA_TEST_ASSERT(brush_hit.x==8 && brush_hit.y==9 && brush_hit.z==10);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_pick_face(object,center,100.0f)==HENKA_ERROR_UNKNOWN);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object)==0U);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,true,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,center,100.0f,true,false)==HENKA_SUCCESS);
        /* Failed allocation must not turn an existing valid selection into an
         * empty selection or partially commit the normal visibility result. */
        henka_memory_test_fail_after(5U);
        const henka_result failed_visibility=sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(failed_visibility==HENKA_ERROR_OUT_OF_MEMORY);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object)==1U);
        /* Floor exclusion, helper and same-owner visibility exceptions. */
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene_excluding(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,blocker,&selected)==HENKA_SUCCESS && selected==1U);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
            blocker,center,100.0f,false,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_flags(scene,blocker,HENKA_SCENE_ENTITY_FLAG_HELPER)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        HENKA_TEST_ASSERT(henka_scene_set_entity_flags(scene,blocker,0U)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_tag(scene,blocker,"ground")==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_surface_point(object,center,100.0f,&brush_hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_tag(scene,blocker,"prop")==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_surface_point(object,center,100.0f,&brush_hit)==HENKA_ERROR_UNKNOWN);
        HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(scene,blocker,entity)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(scene,blocker,blocker)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene,blocker,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene,blocker,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_renderer_enabled(scene,blocker,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        HENKA_TEST_ASSERT(henka_scene_set_entity_renderer_enabled(scene,blocker,true)==HENKA_SUCCESS);
        material.alpha_mode=HENKA_MATERIAL_ALPHA_BLENDED;
        HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,blocker,material)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        material.alpha_mode=HENKA_MATERIAL_ALPHA_OPAQUE;
        HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,blocker,material)==HENKA_SUCCESS);
        henka_mesh* small_panel = NULL;
        HENKA_TEST_ASSERT(henka_mesh_create_plane(engine,0.0005f,0.0005f,&small_panel)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene,blocker,small_panel)==HENKA_SUCCESS);
        block_transform.rotation=henka_quat_from_axis_angle((henka_vec3){1,0,0},HENKA_PI*0.5f);
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,blocker,block_transform)==HENKA_SUCCESS);
        henka_scene_occlusion_sample tiny_samples[3]={
            {center,5.0f,false}, {center,2.9f,false}, {{{0.001f,0,5},{0,0,-1}},5.0f,false}};
        HENKA_TEST_ASSERT(henka_scene_test_opaque_occlusion(scene,&camera,entity,HENKA_INVALID_ENTITY,
            tiny_samples,3U)==HENKA_SUCCESS && tiny_samples[0].occluded &&
            !tiny_samples[1].occluded && !tiny_samples[2].occluded);
        HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene,blocker,cube)==HENKA_SUCCESS);
        henka_mesh_destroy(small_panel);
        block_transform.rotation=henka_quat_identity();
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,blocker,block_transform)==HENKA_SUCCESS);
        /* Real mesh opening covering the sampled AABB but not the ray. */
        henka_authoring_mesh* frame=NULL;
        const float strips[4][4]={
            {-1,-1,-.6f,1},{.6f,-1,1,1},{-.6f,-1,.6f,-.6f},{-.6f,.6f,.6f,1}};
        HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&frame)==HENKA_SUCCESS);
        for (size_t strip=0;strip<4;++strip)
        {
            const float* s=strips[strip];
            const henka_vec3 p[4]={{s[0],s[1],0},{s[2],s[1],0},{s[2],s[3],0},{s[0],s[3],0}};
            henka_authoring_vertex_id v[4];
            henka_authoring_face_id f;
            for (size_t i=0;i<4;++i)
                HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(frame,p[i],(henka_vec2){0,0},0U,&v[i])==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(frame,v,4,0U,true,&f)==HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(henka_mesh_create_from_authoring_mesh(engine,frame,&hole_mesh)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene,blocker,hole_mesh)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene,blocker,
            (henka_bounds){{0,0,0},{1,1,0}})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,center,100.0f,false,false)==HENKA_SUCCESS);
        block_transform.position.x=1.6f;
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,blocker,block_transform)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==0U);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,center,100.0f,false,false)==HENKA_ERROR_UNKNOWN);
        /* Hierarchy world-space transform: offset frame opening returned to
         * the center by its parent. A local-only query would remain blocked. */
        const henka_entity parent=henka_scene_create_entity_named(scene,"Foreground parent");
        henka_transform parent_transform=henka_transform_identity();
        parent_transform.position.x=-1.6f;
        HENKA_TEST_ASSERT(parent!=HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,parent,parent_transform)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene,blocker,parent,HENKA_SCENE_PARENT_KEEP_LOCAL)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene,blocker,HENKA_INVALID_ENTITY,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
        henka_scene_destroy_entity(scene,parent);
        /* Choose the same LOD as the renderer, even when the base mesh is an
         * opening. Near cube blocks; beyond its threshold the opening passes. */
        henka_scene_lod_desc lod={0};
        lod.level_count=2U;lod.meshes[0]=cube;lod.meshes[1]=hole_mesh;
        lod.max_distances[0]=10.0f;lod.max_distances[1]=100.0f;
        HENKA_TEST_ASSERT(henka_scene_set_entity_lod(scene,blocker,lod)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==0U);
        lod.max_distances[0]=1.0f;
        HENKA_TEST_ASSERT(henka_scene_set_entity_lod(scene,blocker,lod)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        HENKA_TEST_ASSERT(henka_scene_set_entity_lod(scene,blocker,(henka_scene_lod_desc){0})==HENKA_SUCCESS);
        /* Reflection reverses the foreground face's winding. A single-sided
         * surface facing away does not occlude; double-sided material does. */
        block_transform.position.x=1.6f;
        block_transform.scale.x=-2.0f;
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,blocker,block_transform)==HENKA_SUCCESS);
        material.double_sided=false;
        HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,blocker,material)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==1U);
        material.double_sided=true;
        HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,blocker,material)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS && selected==0U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,face,false)==HENKA_SUCCESS);
        /* Inject a prior GL error: the query reports the error, does not loop
         * draining the context, does not silently mutate the selection. */
        glEnable((GLenum)0xFFFFFFFFU);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_ERROR_RENDERER);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_selected_component_count(object)==1U);
        HENKA_TEST_ASSERT(glGetError()==GL_NO_ERROR);
        henka_scene_destroy_entity(scene,blocker);
        henka_mesh_destroy(hole_mesh);
        henka_mesh_destroy(cube);
        henka_authoring_mesh_destroy(frame);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_move_selected_face_normal(object,0.25f)==HENKA_SUCCESS);
    for (size_t corner=0;corner<5;++corner)
        HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_authoring_mesh_get_vertex(
            sandbox3d_authoring_object_get_mesh(object),vertices[corner])->position.z,0.25f,1e-6f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_rotate_selected_components(
        object,(henka_vec3){0,0,1},1.57079632679f,SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL,
        SANDBOX3D_AUTHORING_ORIENTATION_NORMAL)==HENKA_SUCCESS);
    const henka_vec3 rotated = henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),vertices[0])->position;
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rotated.x,0.8f,1e-5f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rotated.y,-1.2f,1e-5f);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(object)==HENKA_SUCCESS);
    henka_camera ortho = henka_camera_create_orthographic(12,1,0.1f,100);
    ortho.position = camera.position;
    HENKA_TEST_ASSERT(henka_camera_look_at(&ortho,(henka_vec3){0,0,0}));
    transform.position.x = 4;
    transform.rotation = henka_quat_from_axis_angle((henka_vec3){0,1,0},1.2f);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entity,transform)==HENKA_SUCCESS);
    for (unsigned xray=0;xray<2;++xray)
    {
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,xray!=0,&ortho,scene,
            (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(selected==1U);
    }
    transform = henka_transform_identity();
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entity,transform)==HENKA_SUCCESS);
    ortho.far_plane = 3.0f;
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&ortho,scene,
        (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selected==0U);
    ortho.far_plane = 100.0f;
    ortho.near_plane = 6.0f;
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,true,&ortho,scene,
        (henka_viewport){0,0,240,240},object,&selected)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selected==0U);
    /* Reflection changes the world-space winding. X-Ray still intentionally
     * filters rear-facing source surfaces, including mirrored transforms. */
    transform.scale = (henka_vec3){-1,2,1};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entity,transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,true,&camera,scene,
        (henka_viewport){0,0,240,240},object,&selected) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selected == 0U);
    henka_test_destroy_authoring_object(scene, entity, object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

/* Bounded actual editor box selection through a 32x32 authored quad mesh
 * and an independently uploaded 32x32 opaque blocker. Wall times are
 * diagnostic, not a performance claim about unrelated scenes/hardware. */
/* The actual viewport hover/click/box paths must agree on source winding,
 * including orthographic/mirrored transforms and standalone loose edges. */
static void henka_test_sandbox3d_component_facing_parity(void)
{
    const size_t allocations=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc desc={24U,40U,16U,8U};
    const henka_vec3 p[6]={{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0},{2,-1,0},{2,1,0}};
    henka_authoring_mesh* source=NULL;
    henka_scene* scene=NULL;
    henka_engine* engine=NULL;
    sandbox3d_authoring_object* object=NULL;
    henka_engine_config cfg={0};
    cfg.application_name="Component winding parity";cfg.window_width=320;cfg.window_height=240;
    HENKA_TEST_ASSERT(henka_engine_create(&cfg,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    henka_authoring_vertex_id v[6];
    for(size_t i=0;i<6U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,p[i],(henka_vec2){0,0},0U,&v[i])==HENKA_SUCCESS);
    henka_authoring_face_id face;
    henka_authoring_edge_id edge,loose;
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,v,4U,0U,true,&face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(source,v[0],v[1],&edge)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(source,v[4],v[5],false,&loose)==HENKA_SUCCESS);
    henka_entity entity;
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(engine,scene,source,"Winding parity",&entity,&object)==HENKA_SUCCESS);
    sandbox3d_modeling_selection_session session={0};
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_begin(&session,(henka_vec2){1,1},512,512,
        SANDBOX3D_MODELING_SELECTION_REPLACE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_update(&session,(henka_vec2){511,511},5)==HENKA_SUCCESS);
    bool passed=true;
    for(size_t ortho=0;ortho<2U;++ortho)
    {
        henka_camera camera=ortho?henka_camera_create_orthographic(12,1,.1f,100):
            henka_camera_create_perspective(1.3f,1,.1f,100);
        camera.position=(henka_vec3){0,0,8};
        HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
        for(size_t mirror=0;mirror<2U;++mirror)
        {
            henka_transform t=henka_transform_identity();
            t.scale=(henka_vec3){mirror?-1.f:1.f,2,1};
            HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entity,t)==HENKA_SUCCESS);
            const sandbox3d_authoring_selection_mode modes[3]={SANDBOX3D_AUTHORING_SELECTION_FACE,
                SANDBOX3D_AUTHORING_SELECTION_EDGE,SANDBOX3D_AUTHORING_SELECTION_VERTEX};
            const uint32_t ids[3]={face,edge,v[0]};
            const henka_vec3 samples[3]={{0,0,0},{0,-2,0},{mirror?1.f:-1.f,-2,0}};
            for(size_t mode=0;mode<3U;++mode)
            {
                sandbox3d_authoring_object_set_selection_mode(object,modes[mode]);
                for(size_t xray=0;xray<2U;++xray)
                {
                    henka_vec2 screen;float depth,maximum;henka_ray ray;
                    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera,512,512,samples[mode],&screen,&depth)==HENKA_SUCCESS);
                    HENKA_TEST_ASSERT(henka_camera_screen_pick_segment(&camera,512,512,screen,&ray,&maximum)==HENKA_SUCCESS);
                    uint32_t hovered=HENKA_AUTHORING_INVALID_ID;
                    const henka_result expected=mirror?HENKA_ERROR_UNKNOWN:HENKA_SUCCESS;
                    const henka_result r=sandbox3d_modeling_selection_find_visible_component(scene,&camera,object,HENKA_INVALID_ENTITY,
                        ray,maximum,xray!=0,&hovered);
                    printf("FACING-PARITY ortho=%zu mirror=%zu mode=%zu xray=%zu hover=%d id=%u\n",ortho,mirror,mode,xray,(int)r,(unsigned)hovered);
                    if(r!=expected||hovered!=(mirror?HENKA_AUTHORING_INVALID_ID:ids[mode])) passed=false;
                    if(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,HENKA_INVALID_ENTITY,
                        ray,maximum,xray!=0,false)!=expected) passed=false;
                    size_t selected=SIZE_MAX;
                    const size_t expected_count=mode==0?(mirror?0U:1U):mode==1?(mirror?1U:5U):(mirror?2U:6U);
                    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,xray!=0,&camera,scene,
                        (henka_viewport){0,0,512,512},object,&selected)==HENKA_SUCCESS);
                    printf("FACING-PARITY box=%zu expected=%zu\n",selected,expected_count);
                    if(selected!=expected_count) passed=false;
                    if(mode==2U)
                    {
                        const henka_vec3 endpoint={mirror?-2.f:2.f,-2,0};
                        HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera,512,512,endpoint,&screen,&depth)==HENKA_SUCCESS);
                        HENKA_TEST_ASSERT(henka_camera_screen_pick_segment(&camera,512,512,screen,&ray,&maximum)==HENKA_SUCCESS);
                        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component(scene,&camera,object,HENKA_INVALID_ENTITY,
                            ray,maximum,xray!=0,&hovered)==HENKA_SUCCESS&&hovered==v[4]);
                    }
                }
            }
        }
    }
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);

    /* A nearer rear-facing polygon and farther aligned front polygon.
     * Raw geometric ranking remains unchanged. Normal respects the actual
     * nearest source occluder; X-Ray finds the eligible front candidate
     * instead of choosing a backface or losing the click entirely. */
    source=NULL;object=NULL;
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    henka_authoring_vertex_id layered[8];
    for(size_t i=0;i<8U;++i)
    {
        henka_vec3 value=p[i%4U];if(i>=4U) value.z=1;
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,value,(henka_vec2){0,0},0U,&layered[i])==HENKA_SUCCESS);
    }
    henka_authoring_face_id front,back;
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,layered,4U,0U,true,&front)==HENKA_SUCCESS);
    const henka_authoring_vertex_id reversed[4]={layered[7],layered[6],layered[5],layered[4]};
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,reversed,4U,0U,true,&back)==HENKA_SUCCESS);
    henka_authoring_edge_id front_edge,back_edge;
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(source,layered[0],layered[1],&front_edge)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(source,layered[4],layered[5],&back_edge)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(engine,scene,source,"Layered winding parity",&entity,&object)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_orthographic(10,1,.1f,100);
    camera.position=(henka_vec3){0,0,5};HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    const sandbox3d_authoring_selection_mode modes[3]={SANDBOX3D_AUTHORING_SELECTION_FACE,
        SANDBOX3D_AUTHORING_SELECTION_EDGE,SANDBOX3D_AUTHORING_SELECTION_VERTEX};
    const uint32_t front_ids[3]={front,front_edge,layered[0]},back_ids[3]={back,back_edge,layered[4]};
    const henka_vec3 samples[3]={{0,0,5},{0,-1,5},{-1,-1,5}};
    for(size_t mode=0;mode<3U;++mode)
    {
        sandbox3d_authoring_object_set_selection_mode(object,modes[mode]);
        const henka_ray ray={samples[mode],{0,0,-1}};
        uint32_t result_id=HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_find_component(object,ray,100,&result_id)==HENKA_SUCCESS&&result_id==back_ids[mode]);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component(scene,&camera,object,HENKA_INVALID_ENTITY,
            ray,100,true,&result_id)==HENKA_SUCCESS&&result_id==front_ids[mode]);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,HENKA_INVALID_ENTITY,
            ray,100,true,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object)==front_ids[mode]);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,HENKA_INVALID_ENTITY,
            ray,100,false,false)==HENKA_ERROR_UNKNOWN);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object)==front_ids[mode]);
    }
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations);
    HENKA_TEST_ASSERT(passed);
}

static void henka_test_sandbox3d_dense_box_occlusion(void)
{
    const henka_authoring_mesh_desc desc={1100U,2200U,1050U,4U};
    henka_authoring_vertex_id vertices[1089];
    henka_authoring_mesh* source=NULL;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    sandbox3d_authoring_object* object=NULL;
    henka_mesh* blocker_mesh=NULL;
    henka_shader* shader=NULL;
    henka_engine_config config={0};
    henka_material material=henka_material_default();
    henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,.1f,200.0f);
    henka_transform transform=henka_transform_identity();
    sandbox3d_modeling_selection_session session={0};
    const size_t allocations=henka_memory_get_allocation_count();
    henka_entity target,blocker;
    size_t selected;
    config.application_name="Henka dense component occlusion";
    config.window_width=320;config.window_height=240;config.enable_vsync=false;config.asset_base_path=".";
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_make_quad_grid(source,32U,32U,vertices,1089U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(engine,scene,source,
        "Dense target",&target,&object)==HENKA_SUCCESS);
    /* Exercise the production paired registry's two fallible allocations,
     * including growth through 64, sparse slot preservation and clearing of
     * newly available ownership slots. No dummy dereference. */
    sandbox3d_authoring_object** registry=NULL;
    sandbox3d_authoring_physics_binding* bindings=NULL;
    size_t capacity=0U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_registry_reserve(&registry,&bindings,&capacity,64U));
    HENKA_TEST_ASSERT(capacity>=64U);
    registry[63]=object;
    bindings[62]=(sandbox3d_authoring_physics_binding){object,1U};
    sandbox3d_authoring_object** previous_registry=registry;
    sandbox3d_authoring_physics_binding* previous_bindings=bindings;
    const size_t old_capacity=capacity;
    for(size_t budget=0;budget<2;++budget)
    {
        const size_t existing_allocations=henka_memory_get_allocation_count();
        henka_memory_test_fail_after(budget);
        const bool reserved=sandbox3d_authoring_registry_reserve(&registry,&bindings,&capacity,old_capacity+1U);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(!reserved&&registry==previous_registry&&bindings==previous_bindings&&capacity==old_capacity);
        HENKA_TEST_ASSERT(registry[63]==object&&bindings[62].object==object&&bindings[62].body==1U&&
            henka_memory_get_allocation_count()==existing_allocations);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_registry_reserve(&registry,&bindings,&capacity,73U));
    HENKA_TEST_ASSERT(capacity>=73U&&registry[63]==object&&bindings[62].object==object&&bindings[62].body==1U);
    for(size_t slot=old_capacity;slot<capacity;++slot)
        HENKA_TEST_ASSERT(!registry[slot]&&!bindings[slot].object);
    henka_free(registry);henka_free(bindings);
    HENKA_TEST_ASSERT(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)==HENKA_SUCCESS);
    material.shader=shader;
    HENKA_TEST_ASSERT(henka_mesh_create_from_authoring_mesh(engine,source,&blocker_mesh)==HENKA_SUCCESS);
    blocker=henka_scene_create_entity_named(scene,"Dense foreground");
    HENKA_TEST_ASSERT(blocker!=HENKA_INVALID_ENTITY);
    transform.position=(henka_vec3){-8,-10,-8};
    transform.scale=(henka_vec3){1.5f,1,1.5f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,blocker,transform)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene,blocker,blocker_mesh)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,blocker,material)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene,blocker,
        (henka_bounds){{16,0,16},{16,0,16}})==HENKA_SUCCESS);
    camera.position=(henka_vec3){16,-60,8};
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){16,0,16}));
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_begin(&session,(henka_vec2){1,1},512,512,
        SANDBOX3D_MODELING_SELECTION_REPLACE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_update(&session,(henka_vec2){511,511},5)==HENKA_SUCCESS);
    Uint64 start=SDL_GetTicksNS();
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
        (henka_viewport){0,0,512,512},object,&selected)==HENKA_SUCCESS && selected==0U);
    const double blocked_ms=(double)(SDL_GetTicksNS()-start)/1000000.0;
    start=SDL_GetTicksNS();
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,true,&camera,scene,
        (henka_viewport){0,0,512,512},object,&selected)==HENKA_SUCCESS && selected==1024U);
    const double xray_ms=(double)(SDL_GetTicksNS()-start)/1000000.0;
    /* Lazy face-slot storage fails after all five selection arrays and
     * three prepared index allocations. Existing selected faces stay intact. */
    henka_memory_test_fail_after(8U);
    const henka_result failed_face_slots=sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
        (henka_viewport){0,0,512,512},object,&selected);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed_face_slots==HENKA_ERROR_OUT_OF_MEMORY&&
        sandbox3d_authoring_object_get_selected_component_count(object)==1024U);
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene,blocker,false)==HENKA_SUCCESS);
    /* Compare an entire screen stroke with independent single ray picks.
     * The 32 by 32 grid has a separate UV repeat on each face. */
    {
        const henka_vec2 from = {184, 256}, to = {328, 256};
        sandbox3d_projection_stroke segment = {0};
        HENKA_TEST_ASSERT(sandbox3d_projection_segment(&segment, object, &camera,
            512, 512, from, from, 5U) == HENKA_SUCCESS);
        sandbox3d_projection_stroke reference = segment;
        const size_t live = henka_memory_get_allocation_count();
        const Uint64 begin = SDL_GetTicksNS();
        HENKA_TEST_ASSERT(sandbox3d_projection_segment(&segment, object, &camera,
            512, 512, from, to, 5U) == HENKA_SUCCESS);
        const double elapsed = (double)(SDL_GetTicksNS() - begin) / 1000000.0;
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == live);
        for (int x = 185; x <= 328; ++x)
        {
            henka_ray brush_ray;
            float limit;
            HENKA_TEST_ASSERT(henka_camera_screen_pick_segment(&camera, 512, 512,
                (henka_vec2){(float)x, 256}, &brush_ray, &limit) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(sandbox3d_projection_sample(&reference, object, brush_ray,
                limit, 5U) == HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(segment.connected && segment.face == reference.face &&
            segment.column == reference.column && segment.row == reference.row &&
            segment.uv.x == reference.uv.x && segment.uv.y == reference.uv.y);
        HENKA_TEST_ASSERT(memcmp(&segment.candidate, &reference.candidate, sizeof(segment.candidate)) == 0);
        HENKA_TEST_ASSERT(memcmp(&segment.candidate, &segment.initial, sizeof(segment.initial)) != 0);
        HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene, blocker, true) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_projection_segment(&segment, object, &camera,
            512, 512, to, from, 5U) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!segment.connected &&
            memcmp(&segment.candidate, &reference.candidate, sizeof(segment.candidate)) == 0);
        HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene, blocker, false) == HENKA_SUCCESS);
        printf("DENSE-PROJECTION faces=1024 pixels=144 elapsed_ms=%.3f\n", elapsed);
    }
    start=SDL_GetTicksNS();
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
        (henka_viewport){0,0,512,512},object,&selected)==HENKA_SUCCESS && selected==1024U);
    const double visible_ms=(double)(SDL_GetTicksNS()-start)/1000000.0;
    printf("DENSE-OCCLUSION target_faces=1024 blocker_triangles=2048 box=512x512 blocked_ms=%.3f xray_ms=%.3f hidden_blocker_ms=%.3f\n",
        blocked_ms,xray_ms,visible_ms);
    /* Box selection knows each projected candidate. Overlapping click
     * proximity radii must not suppress real visible distant components. */
    for (size_t mode=0;mode<2U;++mode)
    {
        sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        start=SDL_GetTicksNS();
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,512,512},object,&selected)==HENKA_SUCCESS);
        printf("DENSE-PERSPECTIVE mode=%s selected=%zu normal_ms=%.3f\n",
            mode?"edge":"vertex",selected,(double)(SDL_GetTicksNS()-start)/1000000.0);
        HENKA_TEST_ASSERT(selected==(mode?2112U:1089U));
        /* Pointer interaction timing is diagnostic for this actual dense
         * mesh only; no hardware-independent performance claim or cap. */
        uint32_t hit_id=HENKA_AUTHORING_INVALID_ID,first_hit=HENKA_AUTHORING_INVALID_ID;
        henka_result first_result=HENKA_ERROR_UNKNOWN;
        henka_ray old_ray;float old_length;
        HENKA_TEST_ASSERT(henka_camera_screen_pick_segment(&camera,512,512,(henka_vec2){256,256},&old_ray,&old_length)==HENKA_SUCCESS);
        start=SDL_GetTicksNS();
        for(size_t repeat=0;repeat<8U;++repeat)
        {
            const henka_result hit=sandbox3d_modeling_selection_find_visible_component(scene,&camera,object,
                HENKA_INVALID_ENTITY,old_ray,old_length,true,&hit_id);
            HENKA_TEST_ASSERT(hit==HENKA_SUCCESS||hit==HENKA_ERROR_UNKNOWN);
        }
        const double raw_mean=(double)(SDL_GetTicksNS()-start)/8000000.0;
        start=SDL_GetTicksNS();
        for(size_t repeat=0;repeat<8U;++repeat)
        {
            const henka_result hit=sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&camera,
                (henka_viewport){0,0,512,512},(henka_vec2){256,256},object,HENKA_INVALID_ENTITY,1,true,&hit_id);
            HENKA_TEST_ASSERT(hit==HENKA_SUCCESS||hit==HENKA_ERROR_UNKNOWN);
            if(!repeat){first_result=hit;first_hit=hit_id;}
            else HENKA_TEST_ASSERT(hit==first_result&&hit_id==first_hit);
        }
        printf("DENSE-SCREEN-POINTER mode=%s queries=8 raw_mean_ms=%.3f screen_mean_ms=%.3f\n",mode?"edge":"vertex",
            raw_mean,(double)(SDL_GetTicksNS()-start)/8000000.0);

    }
    /* Direct prepared-vs-reference oracle across every source vertex/edge
     * and deterministic oblique rays, independent of selected-set counts. */
    const henka_authoring_mesh* actual=sandbox3d_authoring_object_get_mesh(object);
    for(size_t mirror=0;mirror<2;++mirror)
    {
        henka_transform t=henka_transform_identity();
        if(mirror){t.scale=(henka_vec3){-1.0f,1.0f,1.0f};t.position.x=32;}
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,target,t)==HENKA_SUCCESS);
        sandbox3d_authoring_occlusion* prepared=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_occlusion_prepare(object,&prepared)==HENKA_SUCCESS && prepared);
        printf("DENSE-PREPARED mirror=%zu bytes=%zu\n",mirror,sandbox3d_authoring_occlusion_bytes(prepared));
        for(size_t mode=0;mode<2;++mode)
        {
            sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
            const henka_authoring_mesh_desc dims=henka_authoring_mesh_get_desc(actual);
            for(size_t slot=0;slot<(mode?dims.max_edges:dims.max_vertices);++slot)
            {
                uint32_t id;
                if((mode?henka_authoring_mesh_get_edge_id_at(actual,slot,&id):
                    henka_authoring_mesh_get_vertex_id_at(actual,slot,&id))!=HENKA_SUCCESS) continue;
                const henka_authoring_edge* e=mode?henka_authoring_mesh_get_edge(actual,id):NULL;
                const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(actual,e?e->vertices[0]:id);
                henka_vec3 w=v->position;
                if(e) w=henka_vec3_scale(henka_vec3_add(w,henka_authoring_mesh_get_vertex(actual,e->vertices[1])->position),.5f);
                if(mirror) w.x=32-w.x;
                const henka_vec3 direction=henka_vec3_normalize(henka_vec3_subtract(w,camera.position));
                const henka_ray ray={camera.position,direction};
                const float distance=henka_vec3_dot(henka_vec3_subtract(w,camera.position),direction);
                bool oracle=true,fast=false;
                HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_self_occlusion(object,ray,id,distance,&oracle)==HENKA_SUCCESS);
                HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_prepared_self_occlusion(object,prepared,ray,id,distance,&fast)==HENKA_SUCCESS);
                HENKA_TEST_ASSERT(oracle==fast);
            }
        }
        t.position.z+=1;
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,target,t)==HENKA_SUCCESS);
        bool stale_visible=false;
        uint32_t existing_edge;
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_edge_id_at(actual,0,&existing_edge)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_prepared_self_occlusion(object,prepared,
            (henka_ray){{0,1,0},{0,-1,0}},existing_edge,1,&stale_visible)==HENKA_ERROR_INVALID_STATE&&stale_visible);
        sandbox3d_authoring_occlusion_destroy(prepared);
    }
    /* Orthographic close view of the same dense geometry permits each
     * component's ray tolerance to remain smaller than adjacent spacing.
     * This measures real source visibility work, not coincident candidates. */
    henka_transform front_view=henka_transform_identity();
    front_view.rotation=henka_quat_from_axis_angle((henka_vec3){1,0,0},-HENKA_PI*.5f);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,target,front_view)==HENKA_SUCCESS);
    camera=henka_camera_create_orthographic(34.0f,1.0f,.1f,100.0f);
    camera.position=(henka_vec3){16,16,5};
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){16,16,0}));
    for (size_t mode=0;mode<2U;++mode)
    {
        sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        start=SDL_GetTicksNS();
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,512,512},object,&selected)==HENKA_SUCCESS);
        printf("DENSE-SELF-COMPONENT mode=%s selected=%zu normal_ms=%.3f\n",
            mode?"edge":"vertex",selected,(double)(SDL_GetTicksNS()-start)/1000000.0);
        HENKA_TEST_ASSERT(selected==(mode?2112U:1089U));
    }
    henka_scene_destroy_entity(scene,blocker);
    henka_mesh_destroy(blocker_mesh);
    henka_test_destroy_authoring_object(scene,target,object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations);
}

/* Two disconnected fronts in one source. No front vertex/edge is near
 * the rear component rays, but the unrelated large front face blocks them. */
static void henka_test_sandbox3d_self_component_occlusion(bool edge_mode)
{
    const henka_authoring_mesh_desc desc={16U,32U,16U,8U};
    const henka_vec3 positions[8]={
        {-2,-2,1},{2,-2,1},{2,2,1},{-2,2,1},
        {-.4f,-.4f,0},{.4f,-.4f,0},{.4f,.4f,0},{-.4f,.4f,0}};
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id front,rear;
    henka_authoring_edge_id front_edge,rear_edge;
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    sandbox3d_modeling_selection_session session={0};
    henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,.1f,100.0f);
    const size_t allocations=henka_memory_get_allocation_count();
    henka_entity entity;
    size_t selected;
    uint32_t picked;
    config.application_name="Henka self component occlusion";
    config.window_width=320;config.window_height=240;config.enable_vsync=false;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    for (size_t i=0;i<8U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,positions[i],(henka_vec2){0,0},0U,&vertices[i])==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,vertices,4U,0U,true,&front)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,vertices+4U,4U,0U,true,&rear)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(source,vertices[0],vertices[1],&front_edge)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(source,vertices[4],vertices[5],&rear_edge)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(engine,scene,source,
        "Layered source",&entity,&object)==HENKA_SUCCESS);
    camera.position=(henka_vec3){0,0,5};
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_begin(&session,(henka_vec2){100,100},320,320,
        SANDBOX3D_MODELING_SELECTION_REPLACE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_update(&session,(henka_vec2){220,220},5)==HENKA_SUCCESS);
    {
        const uint32_t visible_id=edge_mode?front_edge:vertices[0];
        const uint32_t hidden_id=edge_mode?rear_edge:vertices[4];
        const henka_vec3 point=edge_mode ? (henka_vec3){0,-.4f,0}:positions[4];
        const henka_ray ray={camera.position,henka_vec3_normalize(henka_vec3_subtract(point,camera.position))};
        sandbox3d_authoring_object_set_selection_mode(object,edge_mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        /* Unfiltered source proximity proves the hidden component would be hit. */
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_find_component(object,ray,100.0f,&picked)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(picked==hidden_id);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_select_component(object,visible_id,false)==HENKA_SUCCESS);
        const henka_result click=sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,ray,100.0f,false,false);
        const uint32_t active_after_click=sandbox3d_authoring_object_get_active_component_id(object);
        const henka_result box=sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,320,320},object,&selected);
        printf("SELF-OCCLUSION mode=%s click=%d normal_box_selected=%zu\n",edge_mode?"edge":"vertex",(int)click,selected);
        HENKA_TEST_ASSERT(click==HENKA_ERROR_UNKNOWN);
        HENKA_TEST_ASSERT(active_after_click==visible_id);
        HENKA_TEST_ASSERT(box==HENKA_SUCCESS && selected==0U);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,true,&camera,scene,
            (henka_viewport){0,0,320,320},object,&selected)==HENKA_SUCCESS && selected==4U);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,ray,100.0f,true,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object)==hidden_id);
        const henka_vec3 front_point=edge_mode?(henka_vec3){0,-2,1}:positions[0];
        const henka_ray front_ray={camera.position,henka_vec3_normalize(henka_vec3_subtract(front_point,camera.position))};
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,front_ray,100.0f,false,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object)==visible_id);
    }
    sandbox3d_authoring_occlusion* cached=NULL;
    for(size_t budget=0;budget<3;++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result failed=sandbox3d_authoring_occlusion_prepare(object,&cached);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(failed==HENKA_ERROR_OUT_OF_MEMORY && !cached);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_occlusion_prepare(object,&cached)==HENKA_SUCCESS&&cached);
    for(size_t mode=0;mode<2;++mode)
    {
        sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        for(int x=-5;x<=5;++x) for(int y=-5;y<=5;++y)
        {
            const henka_ray r={{(float)x*.4f,(float)y*.4f,5},{0,0,-1}};
            for(size_t d=0;d<4;++d)
            {
                bool ordinary=false,accelerated=false;
                const float maximum=(float)d+3;
                const uint32_t id=mode?rear_edge:vertices[4];
                HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_self_occlusion(object,r,id,maximum,&ordinary)==HENKA_SUCCESS);
                HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_prepared_self_occlusion(object,cached,r,id,maximum,&accelerated)==HENKA_SUCCESS);
                HENKA_TEST_ASSERT(ordinary==accelerated);
            }
        }
    }
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
        HENKA_INVALID_ENTITY,(henka_ray){{0,0,5},{0,0,-1}},100.0f,false,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object)==front);
    /* Remove the front face using the real modeling transaction: rear
     * components must become visible, not merely be excluded permanently. */
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_delete_selected_faces(object)==HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    bool stale=false;
    HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_prepared_self_occlusion(object,cached,
        (henka_ray){{0,0,5},{0,0,-1}},vertices[4],5,&stale)==HENKA_ERROR_INVALID_STATE&&stale);
    sandbox3d_authoring_occlusion_destroy(cached);
    for (size_t mode=0;mode<2U;++mode)
    {
        sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_apply_scene(&session,false,&camera,scene,
            (henka_viewport){0,0,320,320},object,&selected)==HENKA_SUCCESS && selected==4U);
    }
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations);
}

static void henka_test_sandbox3d_prepared_concave_occlusion(void)
{
    const henka_authoring_mesh_desc desc={80U,100U,20U,8U};
    const henka_vec3 polygon[5]={{-2,-2,0},{2,-2,0},{.5f,0,0},{2,2,0},{-2,2,0}};
    const size_t allocations=henka_memory_get_allocation_count();
    henka_authoring_mesh* source=NULL;
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    sandbox3d_authoring_object* object=NULL;
    henka_engine_config config={0};
    henka_entity target;
    henka_authoring_vertex_id component=HENKA_AUTHORING_INVALID_ID,other=HENKA_AUTHORING_INVALID_ID;
    config.application_name="Prepared concave source oracle";config.window_width=320;config.window_height=240;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    henka_authoring_vertex_id first_vertices[5];
    henka_authoring_face_id first_face=HENKA_AUTHORING_INVALID_ID,duplicate=HENKA_AUTHORING_INVALID_ID;
    for(size_t f=0;f<10;++f)
    {
        henka_authoring_vertex_id ids[5];
        henka_authoring_face_id face;
        for(size_t j=0;j<5;++j)
        {
            henka_vec3 v=polygon[j];
            if(f!=9){v.x+=(float)(f%5)*5;v.z=(float)(f/5);
                if(f%2) v.z+=v.y*.125f;}
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,v,(henka_vec2){0,0},0U,&ids[j])==HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,ids,5U,0U,true,&face)==HENKA_SUCCESS);
        if(f==0){component=ids[0];other=ids[1];first_face=face;memcpy(first_vertices,ids,sizeof(ids));}
        if(f==9) duplicate=face;
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_remove_face(source,first_face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,first_vertices,5U,0U,true,&first_face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(engine,scene,source,"Concave", &target,&object)==HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    {
        uint32_t id;
        float distance;
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_find_component_distance(object,
            (henka_ray){{0,0,-4},{0,0,1}},10,&id,&distance)==HENKA_SUCCESS);
        /* Higher original slot wins the exactly coplanar duplicate, even
         * when the lower slot now has a larger reused generational ID. */
        const henka_authoring_mesh* mesh=sandbox3d_authoring_object_get_mesh(object);
        uint32_t slot0,slot9;
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(mesh,0,&slot0)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_face_id_at(mesh,9,&slot9)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(slot0==first_face && slot9==duplicate && id==duplicate && distance==4);
    }
    henka_authoring_edge_id edge;
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(sandbox3d_authoring_object_get_mesh(object),component,other,&edge)==HENKA_SUCCESS);
    for(size_t mirror=0;mirror<2;++mirror)
    {
        henka_transform t=henka_transform_identity();
        if(mirror)t.scale=(henka_vec3){-1,.5f,2};
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,target,t)==HENKA_SUCCESS);
        sandbox3d_authoring_occlusion* prepared=NULL;
        HENKA_TEST_ASSERT(sandbox3d_authoring_occlusion_prepare(object,&prepared)==HENKA_SUCCESS&&prepared);
        sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
        const henka_ray sample={{0,0,-4},{0,0,1}};
        uint32_t rejected=HENKA_AUTHORING_INVALID_ID;
        float rejected_depth=0;
        henka_memory_test_fail_after(0);
        const henka_result allocation_failed=sandbox3d_authoring_object_find_prepared_face_distance(
            object,prepared,sample,10,&rejected,&rejected_depth);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(allocation_failed==HENKA_ERROR_OUT_OF_MEMORY&&rejected==HENKA_AUTHORING_INVALID_ID);
        for(int x=-40;x<=40;++x) for(int y=-6;y<=6;++y) for(size_t kind=0;kind<4;++kind)
        {
            const henka_ray r={{(float)x*.5f,(float)y*.5f,kind==3?-4.f:4.f},
                kind==0?(henka_vec3){0,0,-1}:kind==1?(henka_vec3){.01f,.05f,-1}:
                kind==2?(henka_vec3){1,0,-.00001f}:(henka_vec3){0,0,1}};
            uint32_t original=HENKA_AUTHORING_INVALID_ID,accelerated=HENKA_AUTHORING_INVALID_ID;
            float od=-1,ad=-1;
            const henka_result ordinary=sandbox3d_authoring_object_find_component_distance(object,r,1000000,&original,&od);
            const henka_result fast=sandbox3d_authoring_object_find_prepared_face_distance(object,prepared,r,1000000,&accelerated,&ad);
            HENKA_TEST_ASSERT(ordinary==fast&&original==accelerated&&od==ad);
        }
        printf("FACE-PREPARED-ORACLE mirror=%zu bytes=%zu cases=4212\n",mirror,sandbox3d_authoring_occlusion_bytes(prepared));
        for(size_t mode=0;mode<2;++mode)
        {
            sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
            for(int x=-9;x<=9;++x) for(int y=-4;y<=4;++y) for(size_t kind=0;kind<3;++kind)
            {
                const henka_ray r={{(float)x*2.0f,(float)y*.5f,4},kind==0?(henka_vec3){0,0,-1}:
                    kind==1?(henka_vec3){.01f,.05f,-1}:(henka_vec3){1,0,-.00001f}};
                bool original=false,accelerated=false;
                HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_self_occlusion(object,r,mode?edge:component,6,&original)==HENKA_SUCCESS);
                HENKA_TEST_ASSERT(sandbox3d_authoring_object_test_prepared_self_occlusion(object,prepared,r,
                    mode?edge:component,6,&accelerated)==HENKA_SUCCESS&&accelerated==original);
            }
        }
        sandbox3d_authoring_occlusion_destroy(prepared);
    }
    henka_test_destroy_authoring_object(scene,target,object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations);
}

static void henka_test_sandbox3d_incident_face_proximity(void)
{
    const henka_authoring_mesh_desc desc={16U,32U,16U,8U};
    const henka_vec3 positions[4]={{-1,-1,0},{1,-1,1},{1,1,1},{-1,1,0}};
    henka_authoring_vertex_id vertices[4];
    henka_authoring_face_id face;
    henka_authoring_edge_id edge;
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,.1f,100.0f);
    const size_t allocations=henka_memory_get_allocation_count();
    henka_entity entity;
    uint32_t id;
    float distance,face_distance;

    config.application_name="Henka incident slanted face proximity";
    config.window_width=320;config.window_height=240;config.enable_vsync=false;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    for (size_t i=0;i<4U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,positions[i],(henka_vec2){0,0},0U,&vertices[i])==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,vertices,4U,0U,true,&face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_find_edge_between_vertices(source,vertices[3],vertices[0],&edge)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(engine,scene,source,
        "Slanted source",&entity,&object)==HENKA_SUCCESS);
    camera.position=(henka_vec3){0,0,5};
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    for (size_t mode=0;mode<2U;++mode)
    {
        const henka_vec3 surface_point=mode?(henka_vec3){-.85f,0,.075f}:(henka_vec3){-.88f,-.88f,.06f};
        const henka_ray ray={camera.position,henka_vec3_normalize(henka_vec3_subtract(surface_point,camera.position))};
        sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_find_component_distance(object,ray,100.0f,&id,&face_distance)==HENKA_SUCCESS && id==face);
        sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        const uint32_t expected=mode?edge:vertices[0];
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_find_component_distance(object,ray,100.0f,&id,&distance)==HENKA_SUCCESS && id==expected);
        /* Demonstrate a genuine preceding triangle hit, not only a depth tie. */
        HENKA_TEST_ASSERT(face_distance<distance-.01f);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_pick_visible_component(scene,&camera,object,
            HENKA_INVALID_ENTITY,ray,100.0f,false,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_active_component_id(object)==expected);
    }
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations);
}

static void henka_test_sandbox3d_exact_component_click_ranking(void)
{
    const henka_authoring_mesh_desc desc={16U,32U,16U,4U};
    const henka_vec3 positions[6]={{.10f,0,1},{.10f,0,2},{0,0,0},{0,0,-1},
        {2.2f,0,0},{3.0f,0,1}};
    henka_authoring_vertex_id v[6];
    henka_authoring_edge_id edge[3];
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    sandbox3d_authoring_object* object=NULL;
    henka_entity entity;
    uint32_t picked;
    float distance;
    config.application_name="Henka exact component click ranking";
    config.window_width=320;config.window_height=240;config.enable_vsync=false;
    HENKA_TEST_ASSERT(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    for (size_t i=0;i<6U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,positions[i],(henka_vec2){0,0},0U,&v[i])==HENKA_SUCCESS);
    for (size_t i=0;i<3U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(source,v[i*2U],v[i*2U+1U],true,&edge[i])==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(engine,scene,source,
        "Exact pointer target",&entity,&object)==HENKA_SUCCESS);
    const henka_ray ray={{0,0,5},{0,0,-1}};
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_VERTEX);
    henka_result result=sandbox3d_authoring_object_find_component_distance(object,ray,100,&picked,&distance);
    const bool vertex_ok=result==HENKA_SUCCESS && picked==v[2] && fabsf(distance-5.0f)<.0001f;
    printf("COMPONENT-CLICK vertex=%u expected=%u result=%d depth=%g\n",picked,v[2],(int)result,(double)distance);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_EDGE);
    distance=0.f;
    result=sandbox3d_authoring_object_find_component_distance(object,ray,100,&picked,&distance);
    const bool parallel_ok=result==HENKA_SUCCESS && picked==edge[1] && fabsf(distance-5.0f)<.0001f;
    printf("COMPONENT-CLICK parallel_edge=%u expected=%u result=%d depth=%g\n",picked,edge[1],(int)result,(double)distance);
    distance=0.f;
    result=sandbox3d_authoring_object_find_component_distance(object,
        (henka_ray){{2.14f,0,5},{0,0,-1}},100,&picked,&distance);
    const bool endpoint_ok=result==HENKA_SUCCESS && picked==edge[2] && fabsf(distance-5.0f)<.0001f;
    printf("COMPONENT-CLICK endpoint_edge=%u expected=%u result=%d depth=%g\n",picked,edge[2],(int)result,(double)distance);
    HENKA_TEST_ASSERT(vertex_ok && parallel_ok && endpoint_ok);
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

/* Reproduce user-visible screen hit envelopes using actual viewport rays,
 * not a world-distance assumption. Standalone point and edge share the
 * exact same screen center so no other logical component can steal aim. */
static void henka_test_sandbox3d_screen_proximity(void)
{
    const size_t allocations=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc desc={24U,40U,16U,8U};
    const henka_vec3 p[7]={{0,0,0},{-20,0,0},{20,0,0},
        {50,50,0},{51,50,0},{51,51,0},{50,51,0}};
    henka_authoring_mesh* source=NULL;
    henka_scene* scene=NULL;
    henka_engine* engine=NULL;
    sandbox3d_authoring_object* object=NULL;
    henka_engine_config cfg={0};
    cfg.application_name="Screen proximity parity";cfg.window_width=320;cfg.window_height=240;
    cfg.asset_base_path=".";cfg.enable_vsync=false;
    HENKA_TEST_ASSERT(henka_engine_create(&cfg,&engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    henka_authoring_vertex_id v[7];
    for(size_t i=0;i<7U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,p[i],(henka_vec2){0,0},0U,&v[i])==HENKA_SUCCESS);
    henka_authoring_face_id face;
    henka_authoring_edge_id edge;
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,v+3,4U,0U,true,&face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(source,v[1],v[2],false,&edge)==HENKA_SUCCESS);
    henka_entity entity;
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(engine,scene,source,"Screen proximity",&entity,&object)==HENKA_SUCCESS);
    bool passed=true;
    for(size_t zoom=0;zoom<2U;++zoom)
    {
        const float height=zoom?100.f:2.f;
        henka_camera camera=henka_camera_create_orthographic(height,1,.1f,100);
        camera.position=(henka_vec3){0,0,5};
        HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
        for(size_t mode=0;mode<2U;++mode)
        {
            sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
            const uint32_t id=mode?edge:v[0];
            size_t last=0U;
            bool four=false,twenty=false;
            for(size_t offset=0U;offset<=80U;++offset)
            {
                const henka_vec2 screen={(float)256+(mode?0.f:(float)offset),(float)256+(mode?(float)offset:0.f)};
                uint32_t selected=HENKA_AUTHORING_INVALID_ID;
                const henka_result r=sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&camera,
                    (henka_viewport){0,0,512,512},screen,object,HENKA_INVALID_ENTITY,1.0f,true,&selected);
                const bool hit=r==HENKA_SUCCESS&&selected==id;
                if(hit) last=offset;
                if(offset==4U) four=hit;
                if(offset==20U) twenty=hit;
            }
            printf("SCREEN-PROXIMITY ortho_height=%.1f viewport=512 mode=%s radius=%zu logical_px at4=%d at20=%d\n",
                height,mode?"edge":"vertex",last,four,twenty);
            if(!four||twenty||last!=(mode?6U:8U)) passed=false;
        }
    }
    for(size_t wide=0;wide<2U;++wide)
    {
        henka_camera camera=henka_camera_create_perspective(wide?1.4f:.4f,1,.1f,100);
        camera.position=(henka_vec3){0,0,5};
        HENKA_TEST_ASSERT(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
        for(size_t mode=0;mode<2U;++mode)
        {
            sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
            for(size_t scale=1;scale<=2U;++scale)
            {
                const henka_viewport viewport={0,0,512,512};uint32_t id;
                const henka_vec2 near_pointer={256+(mode?0.f:4.f*(float)scale),256+(mode?4.f*(float)scale:0.f)};
                const henka_vec2 far_pointer={256+(mode?0.f:20.f*(float)scale),256+(mode?20.f*(float)scale:0.f)};
                HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&camera,viewport,
                    near_pointer,object,HENKA_INVALID_ENTITY,(float)scale,true,&id)==HENKA_SUCCESS&&id==(mode?edge:v[0]));
                HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&camera,viewport,
                    far_pointer,object,HENKA_INVALID_ENTITY,(float)scale,true,&id)==HENKA_ERROR_UNKNOWN);
            }
        }
    }
    henka_camera clip_camera=henka_camera_create_perspective(1,1,1,10);
    clip_camera.position=(henka_vec3){0,0,0};
    HENKA_TEST_ASSERT(henka_camera_look_at(&clip_camera,(henka_vec3){0,0,-1}));
    const henka_viewport viewport={0,0,512,512};
    henka_vec2 a,b;
    HENKA_TEST_ASSERT(!sandbox3d_modeling_selection_project_point(&clip_camera,viewport,(henka_vec3){0,0,-.5f},&a));
    HENKA_TEST_ASSERT(!sandbox3d_modeling_selection_project_point(&clip_camera,viewport,(henka_vec3){0,0,-11},&a));
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_project_edge(&clip_camera,viewport,
        (henka_vec3){0,0,-.5f},(henka_vec3){.5f,0,-3},&a,&b));
    HENKA_TEST_ASSERT(a.x>256&&b.x>a.x&&a.y==256&&b.y==256);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_project_edge(&clip_camera,viewport,
        (henka_vec3){-10,0,-3},(henka_vec3){10,0,-3},&a,&b));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(a.x,0,1e-4f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(b.x,512,1e-4f);
    henka_vec2 clipped[SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES];
    const size_t n=sandbox3d_modeling_selection_project_triangle(&clip_camera,viewport,
        (henka_vec3){-10,-10,-.5f},(henka_vec3){10,-10,-3},(henka_vec3){0,10,-3},clipped);
    HENKA_TEST_ASSERT(n>=3U&&n<=SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES);
    for(size_t j=0;j<n;++j)
        HENKA_TEST_ASSERT(clipped[j].x>=0&&clipped[j].x<=512&&clipped[j].y>=0&&clipped[j].y<=512);
    HENKA_TEST_ASSERT(!sandbox3d_modeling_selection_project_triangle(&clip_camera,viewport,
        (henka_vec3){-1,-1,-.5f},(henka_vec3){1,-1,-.5f},(henka_vec3){0,1,-.5f},clipped));
    /* Actual blocker covers the projected component, not an off-marker
     * cursor four pixels away. Normal must not tunnel beside the blocker;
     * X-Ray intentionally bypasses it. */
    henka_mesh* blocker_mesh=NULL;henka_shader* shader=NULL;
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine,&blocker_mesh)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)==HENKA_SUCCESS);
    henka_material material=henka_material_default();material.shader=shader;
    henka_entity blocker=henka_scene_create_entity_named(scene,"Tiny opaque blocker");
    HENKA_TEST_ASSERT(blocker!=HENKA_INVALID_ENTITY);
    henka_transform block=henka_transform_identity();block.position.z=1;block.scale=(henka_vec3){.05f,.05f,.05f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,blocker,block)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene,blocker,blocker_mesh)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,blocker,material)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene,blocker,(henka_bounds){{0,0,0},{.5f,.5f,.5f}})==HENKA_SUCCESS);
    henka_camera normal_camera=henka_camera_create_orthographic(10,1,.1f,100);
    normal_camera.position=(henka_vec3){0,0,5};HENKA_TEST_ASSERT(henka_camera_look_at(&normal_camera,(henka_vec3){0,0,0}));
    for(size_t mode=0;mode<2U;++mode)
    {
        sandbox3d_authoring_object_set_selection_mode(object,mode?SANDBOX3D_AUTHORING_SELECTION_EDGE:SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        const henka_vec2 pointer={256+(mode?0.f:4.f),256+(mode?4.f:0.f)};
        uint32_t id=HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&normal_camera,viewport,
            pointer,object,HENKA_INVALID_ENTITY,1,true,&id)==HENKA_SUCCESS&&id==(mode?edge:v[0]));
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&normal_camera,viewport,
            pointer,object,HENKA_INVALID_ENTITY,1,false,&id)==HENKA_ERROR_UNKNOWN&&id==HENKA_AUTHORING_INVALID_ID);
    }
    henka_scene_destroy_entity(scene,blocker);
    henka_mesh_destroy(blocker_mesh);blocker_mesh=NULL;
    /* Simulated physical DPI outputs through the real window->framebuffer
     * ->logical->viewport-local conversions. No physical high-DPI device
     * claim: the same UI scale state used by the production converter is
     * set on an isolated test context. */
    henka_ui_context* ui=NULL;HENKA_TEST_ASSERT(henka_ui_create(&ui)==HENKA_SUCCESS);
    const henka_viewport docked={64,48,512,512};
    for(size_t dpi=0;dpi<3U;++dpi)
    {
        const float output_scale=1.0f+(float)dpi*.5f;
        ui->output_scale=output_scale;ui->font_app_scale_percent=100U;
        sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_VERTEX);
        for(size_t offset=4U;offset<=20U;offset+=16U)
        {
            const henka_vec2 window_point={(float)docked.x+256+(float)offset,(float)docked.y+256};
            henka_vec2 framebuffer,logical,local;
            HENKA_TEST_ASSERT(henka_window_point_to_framebuffer_point(640,640,(int)(640*output_scale),
                (int)(640*output_scale),window_point,&framebuffer)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_ui_framebuffer_to_logical(ui,framebuffer,&logical)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_viewport_window_to_local(docked,logical,&local)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(local.x,256+(float)offset,1e-4f);
            uint32_t id;
            HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&normal_camera,docked,
                local,object,HENKA_INVALID_ENTITY,1,true,&id)==(offset==4?HENKA_SUCCESS:HENKA_ERROR_UNKNOWN));
        }
    }
    henka_ui_destroy(ui);
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);

    /* Perspective edge midpoint in the projected image does not have the
     * arithmetic mean of the endpoint depths. For z=2 and z=8 its true
     * depth is 3.2; a blocker at z=4 is behind it, at z=3 is in front. */
    source=NULL;object=NULL;
    const henka_vec3 slanted[8]={{-1,0,-2},{1,0,-8},{0,-2,-.5f},{.5f,-2,-3},
        {-1,1,-3},{1,1,-3},{1,2,-3},{-1,2,-3}};
    henka_authoring_vertex_id sv[8];henka_authoring_edge_id perspective_edge,clipped_edge;
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc,&source)==HENKA_SUCCESS);
    for(size_t i=0;i<8U;++i)
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,slanted[i],(henka_vec2){0,0},0U,&sv[i])==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(source,sv+4,4U,0U,true,&face)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(source,sv[0],sv[1],false,&perspective_edge)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(source,sv[2],sv[3],false,&clipped_edge)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_create_authoring_object_from_source(engine,scene,source,"Perspective sample",&entity,&object)==HENKA_SUCCESS);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_EDGE);
    HENKA_TEST_ASSERT(sandbox3d_modeling_selection_project_edge(&clip_camera,viewport,slanted[0],slanted[1],&a,&b));
    const henka_vec2 midpoint={(a.x+b.x)*.5f,(a.y+b.y)*.5f};
    const henka_vec2 pointer={midpoint.x,midpoint.y+4};
    henka_ray midpoint_ray;float maximum;
    HENKA_TEST_ASSERT(henka_camera_screen_pick_segment(&clip_camera,512,512,midpoint,&midpoint_ray,&maximum)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_mesh_create_cube(engine,&blocker_mesh)==HENKA_SUCCESS);
    blocker=henka_scene_create_entity_named(scene,"Perspective blocker");
    HENKA_TEST_ASSERT(blocker!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene,blocker,blocker_mesh)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,blocker,material)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene,blocker,(henka_bounds){{0,0,0},{.5f,.5f,.5f}})==HENKA_SUCCESS);
    block=henka_transform_identity();block.scale=(henka_vec3){.05f,.05f,.05f};
    const float cosine=henka_vec3_dot(henka_camera_get_forward(&clip_camera),midpoint_ray.direction);
    for(size_t nearer=0;nearer<2U;++nearer)
    {
        const float depth=nearer?3.f:4.f;
        block.position=henka_vec3_add(midpoint_ray.origin,henka_vec3_scale(midpoint_ray.direction,(depth-clip_camera.near_plane)/cosine));
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,blocker,block)==HENKA_SUCCESS);
        uint32_t id;
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&clip_camera,viewport,pointer,
            object,HENKA_INVALID_ENTITY,1,false,&id)==(nearer?HENKA_ERROR_UNKNOWN:HENKA_SUCCESS));
        HENKA_TEST_ASSERT(id==(nearer?HENKA_AUTHORING_INVALID_ID:perspective_edge));
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&clip_camera,viewport,pointer,
            object,HENKA_INVALID_ENTITY,1,true,&id)==HENKA_SUCCESS&&id==perspective_edge);
    }
    henka_scene_destroy_entity(scene,blocker);henka_mesh_destroy(blocker_mesh);

    /* Face boundary proximity obeys the same pixel policy even when the
     * strict pointer ray misses the face. */
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    henka_vec2 boundary;
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&clip_camera,512,512,(henka_vec3){0,1,-3},&boundary,NULL)==HENKA_SUCCESS);
    for(size_t xray=0;xray<2U;++xray)
    {
        uint32_t id;
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&clip_camera,viewport,
            (henka_vec2){boundary.x,boundary.y+4},object,HENKA_INVALID_ENTITY,1,xray!=0,&id)==HENKA_SUCCESS&&id==face);
        HENKA_TEST_ASSERT(sandbox3d_modeling_selection_find_visible_component_at_screen(scene,&clip_camera,viewport,
            (henka_vec2){boundary.x,boundary.y+20},object,HENKA_INVALID_ENTITY,1,xray!=0,&id)==HENKA_ERROR_UNKNOWN);
    }
    henka_test_destroy_authoring_object(scene,entity,object);
    henka_authoring_mesh_destroy(source);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations);
    HENKA_TEST_ASSERT(passed);
}

void henka_test_sandbox3d_object_authoring(void)
{
    henka_test_sandbox3d_screen_proximity();
    henka_test_sandbox3d_exact_component_click_ranking();
    henka_test_sandbox3d_incident_face_proximity();
    henka_test_sandbox3d_self_component_occlusion(false);
    henka_test_sandbox3d_self_component_occlusion(true);
    henka_test_sandbox3d_prepared_concave_occlusion();
    henka_test_sandbox3d_dense_box_occlusion();
    henka_test_sandbox3d_component_facing_parity();
    henka_test_sandbox3d_concave_notch();
    henka_test_sandbox3d_collinear_face_box_selection();
    henka_test_sandbox3d_selection_mode_lifecycle();
    henka_test_sandbox3d_expandable_selection_history();
    henka_test_sandbox3d_object_authoring_scene_policy();
    henka_test_sandbox3d_object_authoring_triangulate_face();
    henka_test_sandbox3d_object_authoring_triangulates_closed_face();
    henka_test_sandbox3d_object_authoring_poke_face();
    henka_test_sandbox3d_modeling_operator_triangulate_face();
    henka_test_sandbox3d_modeling_operator_triangulate_faces();
    henka_test_sandbox3d_modeling_operator_poke_faces();
    henka_test_sandbox3d_modeling_operator_poke_connected_faces();
    henka_test_sandbox3d_modeling_operator_inset_face();
    henka_test_sandbox3d_modeling_operator_inset_faces();
    henka_test_sandbox3d_modeling_operator_face_normal();
    henka_test_sandbox3d_modeling_operator_face_normal_large_face();
    henka_test_sandbox3d_modeling_operator_face_normal_batch();
    henka_test_sandbox3d_modeling_operator_subdivide_face();
    henka_test_sandbox3d_modeling_operator_subdivide_faces();
    henka_test_sandbox3d_modeling_operator_subdivide_vertex_only_contact();
    henka_test_sandbox3d_modeling_operator_subdivide_connected_faces();
    henka_test_sandbox3d_modeling_operator_bevel_faces();
    henka_test_sandbox3d_modeling_operator_bevel_vertices();
    henka_test_sandbox3d_modeling_operator_flip_face();
    henka_test_sandbox3d_modeling_operator_delete_faces();
    henka_test_sandbox3d_modeling_operator_delete_edge();
    henka_test_sandbox3d_modeling_operator_dissolve_edge();
    henka_test_sandbox3d_modeling_operator_dissolve_vertices();
    henka_test_sandbox3d_modeling_operator_delete_vertices();
    henka_test_sandbox3d_modeling_operator_merge_vertices_center();
    henka_test_sandbox3d_modeling_operator_merge_vertices_active();
    henka_test_sandbox3d_modeling_operator_merge_vertices_distance();
    henka_test_sandbox3d_modeling_operator_boundary_loop_fill();
    henka_test_sandbox3d_modeling_operator_boundary_loop_batch_fill();
    henka_test_sandbox3d_modeling_operator_session();
    henka_test_sandbox3d_modeling_operator_face_move_failure_atomicity();
    henka_test_sandbox3d_modeling_operator_loose_extrude();
    henka_test_sandbox3d_modeling_operator_loose_vertex_batch_extrude();
    henka_test_sandbox3d_modeling_operator_boundary_vertex_batch_extrude();
    henka_test_sandbox3d_modeling_operator_interior_vertex_batch_extrude();
    henka_test_sandbox3d_modeling_operator_connected_interior_vertex_region_extrude();
    henka_test_sandbox3d_modeling_operator_surface_vertex_extrude();
    henka_test_sandbox3d_modeling_operator_connected_boundary_vertex_extrude();
    henka_test_sandbox3d_modeling_operator_boundary_edge_extrude();
    henka_test_sandbox3d_modeling_operator_interior_edge_extrude();
    henka_test_sandbox3d_modeling_operator_closed_interior_edge_loop_extrude();
    henka_test_sandbox3d_modeling_operator_multi_face_closed_interior_edge_loop_extrude();
    henka_test_sandbox3d_modeling_operator_generalized_closed_interior_edge_fan_extrude();
    henka_test_sandbox3d_modeling_operator_boundary_edge_chain_extrude();
    henka_test_sandbox3d_modeling_operator_closed_boundary_edge_chain_extrude();
    henka_test_sandbox3d_modeling_operator_multi_boundary_edge_extrude();
    henka_test_sandbox3d_modeling_operator_connected_interior_edge_extrude();
    henka_test_sandbox3d_modeling_operator_disjoint_interior_edge_extrude();
    henka_test_sandbox3d_modeling_operator_multi_path_interior_edge_extrude();
    henka_test_sandbox3d_modeling_operator_face_extrude();
    henka_test_sandbox3d_modeling_operator_face_region_extrude();
    henka_test_sandbox3d_sparse_face_region_extrude();
    henka_test_sandbox3d_modeling_operator_face_region_preview();
    henka_test_sandbox3d_simplify_modifier_preview();
    henka_test_sandbox3d_modifier_stack_preview();
    henka_test_sandbox3d_weight_stroke_samples();
    henka_test_sandbox3d_skin_preview();
    henka_test_sandbox3d_clip_playback();
    henka_test_sandbox3d_owned_clip_timeline();
    henka_test_sandbox3d_rig_weight_authoring();
    henka_test_sandbox3d_character_asset_import();
    henka_test_sandbox3d_auto_uv_preview();
    henka_test_sandbox3d_harmonic_uv_preview();
    henka_test_sandbox3d_sculpt_symmetry_preview();
    henka_test_sandbox3d_sculpt_preview();
    henka_test_sandbox3d_sculpt_quad_preview();
    henka_test_sandbox3d_modeling_operator_uv_face_workflow();
    henka_test_sandbox3d_modeling_operator_uv_island_workflow();
    henka_test_sandbox3d_modeling_operator_uv_global_workflow();
    henka_test_sandbox3d_modeling_operator_uv_cylindrical_workflow();
    henka_test_sandbox3d_modeling_operator_uv_spherical_workflow();
    henka_test_sandbox3d_loose_renderer_bridge();
    henka_test_sandbox3d_loose_component_creation();
    henka_test_sandbox3d_object_authoring_quad_recovery_workflow();
    henka_test_sandbox3d_object_authoring_duplicate();
    henka_test_sandbox3d_object_authoring_source_persistence();
    henka_test_sandbox3d_object_authoring_face_material_bindings();
    henka_test_sandbox3d_object_authoring_clone_bridge();
    henka_test_sandbox3d_object_authoring_large_face_render_bridge();
    henka_test_sandbox3d_object_authoring_large_face_interactions();
    henka_test_sandbox3d_object_authoring_model_primitive_bridge();
    henka_test_sandbox3d_object_authoring_real_gltf_import_bridge();
    henka_test_sandbox3d_object_authoring_real_obj_import_bridge();
    henka_test_sandbox3d_obj_polygon_fallback_and_file();
    henka_test_sandbox3d_object_authoring_preserves_close_import_vertices();
    henka_test_sandbox3d_object_authoring_rejects_unquantizable_position();
    henka_test_sandbox3d_object_authoring_component_selection();
    henka_test_sandbox3d_object_authoring_hover_query_preserves_selection();
    henka_test_sandbox3d_object_authoring_edge_ring_exact_grid();
    henka_test_sandbox3d_object_authoring_edge_loop_exact_grid();
    henka_test_sandbox3d_object_authoring_edge_bridge();
    henka_test_sandbox3d_object_authoring_boundary_edge_pair_batch_bridge();
    henka_test_sandbox3d_object_authoring_edge_chain_bridge();
    henka_test_sandbox3d_object_authoring_closed_boundary_loop_bridge();
    henka_test_sandbox3d_object_authoring_boundary_loop_fill();
    henka_test_sandbox3d_object_authoring_edge_flip();
    henka_test_sandbox3d_object_authoring_edge_dissolve();
    henka_test_sandbox3d_object_authoring_edge_dissolve_batch();
    henka_test_sandbox3d_object_authoring_edge_delete();
    henka_test_sandbox3d_object_authoring_loose_edge_delete_batch();
    henka_test_sandbox3d_object_authoring_face_edge_delete_batch();
    henka_test_sandbox3d_object_authoring_face_edge_delete_batch_large_capacity();
    henka_test_sandbox3d_object_authoring_edge_bevel();
    henka_test_sandbox3d_object_authoring_multi_edge_bevel();
    henka_test_sandbox3d_object_authoring_connected_interior_edge_bevel();
    henka_test_sandbox3d_object_authoring_branching_interior_edge_bevel();
    henka_test_sandbox3d_object_authoring_adaptive_isolated_loop_cut();
    henka_test_sandbox3d_object_authoring_loop_cut();
    henka_test_sandbox3d_object_authoring_multi_face_loop_cut();
    henka_test_sandbox3d_object_authoring_quad_strip_loop_cut();
    henka_test_sandbox3d_object_authoring_quad_strip_batch_loop_cut();
    henka_test_sandbox3d_object_authoring_connected_quad_strip_batch_loop_cut();
    henka_test_sandbox3d_object_authoring_intersecting_quad_strip_network_loop_cut();
    henka_test_sandbox3d_object_authoring_closed_quad_ring_loop_cut();
    henka_test_sandbox3d_object_authoring_edge_loop_slide();
    henka_test_sandbox3d_object_authoring_batch_edge_loop_slide();
    henka_test_sandbox3d_object_authoring_interior_edge_bevel();
    henka_test_sandbox3d_object_authoring_vertex_extrude();
    henka_test_sandbox3d_object_authoring_closed_vertex_fan();
    henka_test_sandbox3d_object_authoring_vertex_operations();
    henka_test_sandbox3d_modeling_operator_rip_vertex_face();
    henka_test_sandbox3d_modeling_operator_connect_vertices();
    henka_test_sandbox3d_modeling_operator_transform_components();
    henka_test_sandbox3d_component_gizmo_transaction();
    henka_test_sandbox3d_modeling_operator_proportional_move();
    henka_test_sandbox3d_modeling_operator_smooth_vertices();
    henka_test_sandbox3d_modeling_operator_vertex_batch_extrude();
    henka_test_sandbox3d_authoring_loose_edge_split();
    henka_test_sandbox3d_authoring_face_edge_split();
    henka_test_sandbox3d_modeling_operator_face_edge_split();
    henka_test_sandbox3d_authoring_face_edge_chain_split();
    henka_test_sandbox3d_modeling_operator_face_edge_batch_split();
    henka_test_sandbox3d_authoring_loose_edge_split_persistence();
    henka_test_sandbox3d_authoring_face_edge_split_persistence();
    henka_test_sandbox3d_authoring_shading_boundaries();
    henka_test_sandbox3d_modeling_operator_loose_components();
    henka_test_sandbox3d_modeling_operator_loose_edge_batch_extrude();
    henka_test_sandbox3d_geometry_revision_exhaustion();
    henka_test_sandbox3d_publication_revision_boundary();
    henka_test_sandbox3d_revision_capacity_contract();
    henka_test_sandbox3d_preview_revision_boundary();
    henka_test_sandbox3d_cancel_preview_revision_boundary();
    henka_test_sandbox3d_reload_revision_boundary();
    henka_test_sandbox3d_create_revision_boundary();
    henka_test_sandbox3d_selection_repair_failure();
    henka_test_sandbox3d_object_authoring_high_logical_id_selection();
    henka_test_sandbox3d_object_authoring_scalable_selection();
    henka_test_sandbox3d_object_authoring_connected_scalable_selection();
}

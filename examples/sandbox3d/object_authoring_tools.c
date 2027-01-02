#include "object_authoring_tools.h"
#include "project_path.h"
#include "native_paint_texture.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include <henka/authoring_morph.h>
#include <henka/assets.h>
#include <henka/skeletal_clip_asset.h>
#include <henka/memory.h>
#include <henka/model.h>
#include <henka/persistence.h>
#include <henka/log.h>
#include <henka/scene_document.h>

#include "../../engine/src/core/checked.h"

#define SANDBOX3D_AUTHORING_IMPORT_VERTEX_RESERVE 256U
#define SANDBOX3D_AUTHORING_IMPORT_EDGE_RESERVE 512U
#define SANDBOX3D_AUTHORING_IMPORT_FACE_RESERVE 128U
#define SANDBOX3D_AUTHORING_MAX_REGION_TRANSFORMS 16U
#define SANDBOX3D_AUTHORING_IMPORT_WELD_BUCKET_COUNT 8192U
#define SANDBOX3D_AUTHORING_IMPORT_WELD_CELL_SIZE 0.0001f

typedef struct sandbox3d_authoring_component_selection_snapshot
{
    sandbox3d_authoring_selection_mode mode;
    uint32_t active_component_id;
    uint32_t* ids;
    size_t count;
    bool valid;
} sandbox3d_authoring_component_selection_snapshot;

struct sandbox3d_authoring_object
{
    henka_engine* engine;
    henka_scene* scene;
    henka_entity entity;
    henka_authoring_mesh* mesh;
    henka_authoring_mesh_history* history;
    size_t history_steps;
    henka_mesh* render_mesh;
    uint64_t geometry_revision;
    uint64_t scene_saved_geometry_revision;
    henka_scene_document_id scene_saved_geometry_id;
    char scene_saved_geometry_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char scene_saved_metadata_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_settings* scene_saved_metadata;
    bool scene_saved_material_triangle_candidate;
    henka_mesh* previous_scene_mesh;
    bool had_previous_bounds;
    henka_bounds previous_bounds;
    bool preview_active;
    bool preview_is_modifier;
    bool preview_is_region;
    bool preview_is_sculpt;
    uint32_t preview_sculpt_symmetry_axes;
    bool preview_is_skin;
    henka_skeleton rig;
    henka_skin_binding* skin_binding;
    uint64_t skin_bind_revision;
    henka_skeleton_pose skin_preview_pose;
    henka_skeleton_pose skin_sample_scratch;
    henka_skeletal_clip** animation_clips;
    size_t animation_slot_count;
    size_t animation_slot_capacity;
    size_t animation_slot;
    sandbox3d_gait_profile gait;
    bool startup_clip_enabled;
    size_t startup_clip_slot;
    henka_skeletal_playback startup_clip_mode;
    henka_skeletal_player animation_player;
    bool joint_drag_preview;
    double animation_fraction_ms;
    henka_authoring_modifier_recipe modifier_recipe;
    sandbox3d_paint paint;
    henka_authoring_modifier_recipe preview_modifier_recipe;
    henka_authoring_mesh* preview_mesh;
    henka_mesh* preview_render_mesh;
    bool preview_had_bounds;
    henka_bounds preview_previous_bounds;
    bool preview_had_collider;
    henka_physics_collider_desc preview_previous_collider;
    henka_authoring_face_id preview_selected_face;
    henka_physics_world* physics_world;
    henka_physics_body_id physics_body;
    henka_authoring_face_id selected_face;
    henka_authoring_face_id* selection_history;
    size_t selection_history_capacity;
    size_t selection_history_count;
    size_t selection_history_cursor;
    sandbox3d_authoring_component_selection_snapshot* component_selection_history;
    sandbox3d_authoring_selection_mode selection_mode;
    uint32_t active_component_id;
    /* Bitsets are authoritative membership; sorted ID caches provide stable
     * ascending iteration for the existing authoring consumers. */
    uint64_t* selected_vertex_bits;
    size_t selected_vertex_word_count;
    size_t selected_vertex_slot_capacity;
    uint32_t* selected_vertices;
    size_t selected_vertex_capacity;
    size_t selected_vertex_count;
    uint64_t* selected_edge_bits;
    size_t selected_edge_word_count;
    size_t selected_edge_slot_capacity;
    uint32_t* selected_edges;
    size_t selected_edge_capacity;
    size_t selected_edge_count;
    uint64_t* selected_face_bits;
    size_t selected_face_word_count;
    size_t selected_face_slot_capacity;
    uint32_t* selected_faces;
    size_t selected_face_capacity;
    size_t selected_face_count;
    char* source_path;
    float merge_distance;
    float bevel_width;
};

static henka_result sandbox3d_authoring_allocate_id_scratch(
    size_t capacity,
    uint32_t** out_ids);

static bool sandbox3d_authoring_import_weld_quantize(
    float value,
    int64_t* out_quantized)
{
    const double max_safe_quantized = 9000000000000000000.0;
    const double scaled =
        (double)value / (double)SANDBOX3D_AUTHORING_IMPORT_WELD_CELL_SIZE;
    const double rounded = floor(scaled + 0.5);

    if (out_quantized == NULL || !isfinite(value) || !isfinite(scaled) ||
        !isfinite(rounded) || rounded <= -max_safe_quantized ||
        rounded >= max_safe_quantized)
    {
        return false;
    }
    *out_quantized = (int64_t)rounded;
    return true;
}

static henka_result sandbox3d_authoring_next_geometry_revision(
    const sandbox3d_authoring_object* object,
    uint64_t* out_revision)
{
    if (out_revision != NULL)
    {
        *out_revision = 0U;
    }
    if (object == NULL || out_revision == NULL || object->geometry_revision == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->geometry_revision == UINT64_MAX)
    {
        HENKA_LOG_ERROR(
            "authoring geometry revision exhausted; refusing publication");
        return HENKA_ERROR_LIMIT;
    }
    *out_revision = object->geometry_revision + 1U;
    return HENKA_SUCCESS;
}

static bool sandbox3d_authoring_import_weld_bucket(
    henka_vec3 position,
    size_t* out_bucket)
{
    int64_t quantized_x;
    int64_t quantized_y;
    int64_t quantized_z;
    uint64_t x;
    uint64_t y;
    uint64_t z;
    uint64_t hash;

    if (out_bucket == NULL ||
        !sandbox3d_authoring_import_weld_quantize(position.x, &quantized_x) ||
        !sandbox3d_authoring_import_weld_quantize(position.y, &quantized_y) ||
        !sandbox3d_authoring_import_weld_quantize(position.z, &quantized_z))
    {
        return false;
    }
    x = (uint64_t)quantized_x;
    y = (uint64_t)quantized_y;
    z = (uint64_t)quantized_z;
    hash =
        x * UINT64_C(73856093) ^
        y * UINT64_C(19349663) ^
        z * UINT64_C(83492791);
    *out_bucket = (size_t)(hash % SANDBOX3D_AUTHORING_IMPORT_WELD_BUCKET_COUNT);
    return true;
}

static bool sandbox3d_authoring_import_weld_positions_match(
    henka_vec3 left,
    henka_vec3 right)
{
    /* The hash cell only accelerates candidate discovery. Make Editable
     * must not silently collapse a distinct thin feature. Explicit distance
     * welding is a separate authoring operation. */
    return left.x == right.x && left.y == right.y && left.z == right.z;
}

static henka_result sandbox3d_authoring_copy_source_path(const char* path, char** out_copy)
{
    char* copy;
    size_t length;
    if (path == NULL || path[0] == '\0' || out_copy == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_copy = NULL;
    length = strlen(path);
    if (length > 767U) return HENKA_ERROR_LIMIT;
    copy = henka_calloc(length + 1U, sizeof(*copy));
    if (copy == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    memcpy(copy, path, length + 1U);
    *out_copy = copy;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_set_physics_bounds(
    sandbox3d_authoring_object* object,
    const henka_bounds* bounds)
{
    henka_physics_body_state body_state;

    if (object == NULL || bounds == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->physics_world == NULL || object->physics_body == HENKA_INVALID_PHYSICS_BODY_ID)
    {
        return HENKA_SUCCESS;
    }
    if (henka_physics_body_get_state(
            object->physics_world, object->physics_body, &body_state) != HENKA_SUCCESS ||
        body_state.collider.shape != HENKA_PHYSICS_SHAPE_BOX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    body_state.collider.offset = bounds->center;
    body_state.collider.data.box.half_extents = henka_physics_editor_box_extents(*bounds);
    return henka_physics_body_set_collider(
        object->physics_world, object->physics_body, body_state.collider);
}

static henka_result sandbox3d_authoring_get_physics_collider(
    const sandbox3d_authoring_object* object,
    henka_physics_collider_desc* out_collider)
{
    henka_physics_body_state body_state;

    if (object == NULL || out_collider == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->physics_world == NULL || object->physics_body == HENKA_INVALID_PHYSICS_BODY_ID)
    {
        *out_collider = (henka_physics_collider_desc){0};
        return HENKA_SUCCESS;
    }
    if (henka_physics_body_get_state(
            object->physics_world, object->physics_body, &body_state) != HENKA_SUCCESS ||
        body_state.collider.shape != HENKA_PHYSICS_SHAPE_BOX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_collider = body_state.collider;
    return HENKA_SUCCESS;
}

static void sandbox3d_authoring_restore_physics_collider(
    const sandbox3d_authoring_object* object,
    const henka_physics_collider_desc* collider)
{
    if (object != NULL && collider != NULL && object->physics_world != NULL &&
        object->physics_body != HENKA_INVALID_PHYSICS_BODY_ID)
    {
        (void)henka_physics_body_set_collider(
            object->physics_world, object->physics_body, *collider);
    }
}

static bool sandbox3d_authoring_finite_vec3(henka_vec3 value)
{
    return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

static henka_result sandbox3d_authoring_evaluate_render(
    sandbox3d_authoring_object* object,
    const henka_authoring_mesh* source,
    henka_mesh** out_render_mesh,
    henka_bounds* out_bounds)
{
    henka_vec3 center;
    henka_vec3 extents;
    henka_result result;

    if (object == NULL || object->engine == NULL || source == NULL ||
        out_render_mesh == NULL || out_bounds == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_render_mesh = NULL;
    if (!henka_authoring_mesh_validate(source))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_mesh_create_from_authoring_mesh(
        object->engine, source, out_render_mesh);
    if (result != HENKA_SUCCESS)
    {
        if (*out_render_mesh != NULL)
        {
            henka_mesh_destroy(*out_render_mesh);
            *out_render_mesh = NULL;
        }
        return result;
    }
    result = henka_authoring_mesh_get_bounds(source, &center, &extents);
    if (result != HENKA_SUCCESS)
    {
        henka_mesh_destroy(*out_render_mesh);
        *out_render_mesh = NULL;
        return result;
    }
    out_bounds->center = center;
    out_bounds->extents = extents;
    return HENKA_SUCCESS;
}
static henka_result sandbox3d_authoring_component_slot(
    const henka_authoring_mesh* mesh,
    sandbox3d_authoring_selection_mode mode,
    uint32_t id,
    size_t* out_slot)
{
    if (out_slot != NULL)
    {
        *out_slot = SIZE_MAX;
    }
    if (mesh == NULL || out_slot == NULL || id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    switch (mode)
    {
        case SANDBOX3D_AUTHORING_SELECTION_VERTEX:
            return henka_authoring_mesh_get_vertex_slot(
                mesh, (henka_authoring_vertex_id)id, out_slot);
        case SANDBOX3D_AUTHORING_SELECTION_EDGE:
            return henka_authoring_mesh_get_edge_slot(
                mesh, (henka_authoring_edge_id)id, out_slot);
        case SANDBOX3D_AUTHORING_SELECTION_FACE:
            return henka_authoring_mesh_get_face_slot(
                mesh, (henka_authoring_face_id)id, out_slot);
        default:
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
}

static henka_result sandbox3d_authoring_component_id_at(
    const henka_authoring_mesh* mesh,
    sandbox3d_authoring_selection_mode mode,
    size_t physical_slot,
    uint32_t* out_id)
{
    if (out_id != NULL)
    {
        *out_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_id == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    switch (mode)
    {
        case SANDBOX3D_AUTHORING_SELECTION_VERTEX:
            return henka_authoring_mesh_get_vertex_id_at(
                mesh, physical_slot, (henka_authoring_vertex_id*)out_id);
        case SANDBOX3D_AUTHORING_SELECTION_EDGE:
            return henka_authoring_mesh_get_edge_id_at(
                mesh, physical_slot, (henka_authoring_edge_id*)out_id);
        case SANDBOX3D_AUTHORING_SELECTION_FACE:
            return henka_authoring_mesh_get_face_id_at(
                mesh, physical_slot, (henka_authoring_face_id*)out_id);
        default:
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
}

static bool sandbox3d_authoring_selection_word_count(
    size_t slot_capacity,
    size_t* out_word_count)
{
    size_t rounded_count;
    if (out_word_count == NULL || slot_capacity == 0U ||
        !henka_checked_size_add(slot_capacity, 63U, &rounded_count))
    {
        return false;
    }
    *out_word_count = rounded_count / 64U;
    return *out_word_count > 0U;
}

static void sandbox3d_authoring_selection_destroy(
    uint64_t** bits,
    uint32_t** ids)
{
    if (bits != NULL)
    {
        henka_free(*bits);
        *bits = NULL;
    }
    if (ids != NULL)
    {
        henka_free(*ids);
        *ids = NULL;
    }
}

static henka_result sandbox3d_authoring_selection_build_resized(
    const henka_authoring_mesh* mesh,
    sandbox3d_authoring_selection_mode mode,
    const uint32_t* old_ids,
    size_t old_count,
    size_t slot_capacity,
    uint64_t** out_bits,
    size_t* out_word_count,
    uint32_t** out_ids,
    size_t* out_id_capacity,
    size_t* out_selected_count)
{
    uint64_t* next_bits = NULL;
    uint32_t* next_ids = NULL;
    size_t next_word_count;
    size_t next_count = 0U;
    size_t next_id_capacity;
    size_t bytes;
    size_t index;

    if (mesh == NULL || (old_count > 0U && old_ids == NULL) ||
        out_bits == NULL || out_word_count == NULL || out_ids == NULL ||
        out_id_capacity == NULL || out_selected_count == NULL ||
        !sandbox3d_authoring_selection_word_count(slot_capacity, &next_word_count))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(next_word_count, sizeof(*next_bits), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    next_bits = henka_calloc(next_word_count, sizeof(*next_bits));
    if (next_bits == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    next_id_capacity = old_count < slot_capacity ? old_count : slot_capacity;
    if (next_id_capacity > 0U)
    {
        if (!henka_checked_size_multiply(next_id_capacity, sizeof(*next_ids), &bytes))
        {
            henka_free(next_bits);
            return HENKA_ERROR_LIMIT;
        }
        next_ids = henka_calloc(next_id_capacity, sizeof(*next_ids));
        if (next_ids == NULL)
        {
            henka_free(next_bits);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
    }
    for (index = 0U; index < old_count; ++index)
    {
        const uint32_t id = old_ids[index];
        size_t physical_slot;
        size_t word;
        if (sandbox3d_authoring_component_slot(
                mesh, mode, id, &physical_slot) != HENKA_SUCCESS)
        {
            continue;
        }
        word = physical_slot / 64U;
        if (word >= next_word_count || next_count >= next_id_capacity)
        {
            henka_free(next_ids);
            henka_free(next_bits);
            return HENKA_ERROR_LIMIT;
        }
        next_bits[word] |= UINT64_C(1) << (physical_slot % 64U);
        next_ids[next_count++] = id;
    }
    *out_bits = next_bits;
    *out_word_count = next_word_count;
    *out_ids = next_ids;
    *out_id_capacity = next_id_capacity;
    *out_selected_count = next_count;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_selection_reserve_ids(
    uint32_t** ids,
    size_t* id_capacity,
    size_t required,
    size_t maximum)
{
    size_t next_capacity;
    size_t bytes;
    uint32_t* next_ids;
    if (ids == NULL || id_capacity == NULL || required > maximum)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (required <= *id_capacity)
    {
        return HENKA_SUCCESS;
    }
    next_capacity = *id_capacity == 0U ? 16U : *id_capacity;
    if (next_capacity > maximum) next_capacity = maximum;
    while (next_capacity < required)
    {
        if (next_capacity > maximum / 2U)
        {
            next_capacity = maximum;
        }
        else
        {
            next_capacity *= 2U;
        }
        if (next_capacity < required && next_capacity == maximum)
        {
            return HENKA_ERROR_LIMIT;
        }
    }
    if (!henka_checked_size_multiply(next_capacity, sizeof(*next_ids), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    next_ids = henka_calloc(next_capacity, sizeof(*next_ids));
    if (next_ids == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (*ids != NULL && *id_capacity > 0U)
    {
        if (!henka_checked_size_multiply(*id_capacity, sizeof(*next_ids), &bytes))
        {
            henka_free(next_ids);
            return HENKA_ERROR_LIMIT;
        }
        memcpy(next_ids, *ids, bytes);
    }
    henka_free(*ids);
    *ids = next_ids;
    *id_capacity = next_capacity;
    return HENKA_SUCCESS;
}

static bool sandbox3d_authoring_selection_contains(
    const henka_authoring_mesh* mesh,
    sandbox3d_authoring_selection_mode mode,
    const uint64_t* bits,
    size_t word_count,
    uint32_t id)
{
    size_t physical_slot;
    size_t word;
    if (bits == NULL ||
        sandbox3d_authoring_component_slot(
            mesh, mode, id, &physical_slot) != HENKA_SUCCESS)
    {
        return false;
    }
    word = physical_slot / 64U;
    return word < word_count &&
        (bits[word] & (UINT64_C(1) << (physical_slot % 64U))) != 0U;
}

static henka_result sandbox3d_authoring_selection_add(
    const henka_authoring_mesh* mesh,
    sandbox3d_authoring_selection_mode mode,
    uint64_t* bits,
    size_t word_count,
    size_t slot_capacity,
    uint32_t** ids,
    size_t* id_capacity,
    size_t* selected_count,
    uint32_t id)
{
    size_t index;
    size_t required;
    size_t physical_slot;
    size_t word;
    henka_result reserve_result;

    if (bits == NULL || ids == NULL || id_capacity == NULL ||
        selected_count == NULL ||
        sandbox3d_authoring_component_slot(
            mesh, mode, id, &physical_slot) != HENKA_SUCCESS ||
        !henka_checked_size_add(*selected_count, 1U, &required))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (sandbox3d_authoring_selection_contains(
            mesh, mode, bits, word_count, id))
    {
        return HENKA_SUCCESS;
    }
    if (required > slot_capacity)
    {
        return HENKA_ERROR_LIMIT;
    }
    word = physical_slot / 64U;
    if (physical_slot >= slot_capacity || word >= word_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    reserve_result = sandbox3d_authoring_selection_reserve_ids(
        ids, id_capacity, required, slot_capacity);
    if (reserve_result != HENKA_SUCCESS)
    {
        return reserve_result;
    }
    index = *selected_count;
    while (index > 0U && (*ids)[index - 1U] > id)
    {
        (*ids)[index] = (*ids)[index - 1U];
        --index;
    }
    (*ids)[index] = id;
    ++(*selected_count);
    bits[word] |= UINT64_C(1) << (physical_slot % 64U);
    return HENKA_SUCCESS;
}

static void sandbox3d_authoring_selection_clear(
    uint64_t* bits,
    size_t word_count,
    size_t* selected_count)
{
    if (bits != NULL && selected_count != NULL)
    {
        memset(bits, 0, word_count * sizeof(*bits));
        *selected_count = 0U;
    }
}

static void sandbox3d_authoring_release_selection_buffers(sandbox3d_authoring_object* object)
{
    sandbox3d_authoring_selection_destroy(
        &object->selected_vertex_bits, &object->selected_vertices);
    sandbox3d_authoring_selection_destroy(
        &object->selected_edge_bits, &object->selected_edges);
    sandbox3d_authoring_selection_destroy(
        &object->selected_face_bits, &object->selected_faces);
}

static henka_result sandbox3d_authoring_build_selection_for_mesh(
    const sandbox3d_authoring_object* source,
    sandbox3d_authoring_object* object,
    const henka_authoring_mesh* mesh)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    uint64_t* next_vertex_bits = NULL;
    uint64_t* next_edge_bits = NULL;
    uint64_t* next_face_bits = NULL;
    uint32_t* next_vertices = NULL;
    uint32_t* next_edges = NULL;
    uint32_t* next_faces = NULL;
    size_t next_vertex_words = 0U;
    size_t next_edge_words = 0U;
    size_t next_face_words = 0U;
    size_t next_vertex_capacity = 0U;
    size_t next_edge_capacity = 0U;
    size_t next_face_capacity = 0U;
    size_t next_vertex_count = 0U;
    size_t next_edge_count = 0U;
    size_t next_face_count = 0U;
    henka_result result;

    if (object == NULL || mesh == NULL || !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_selection_build_resized(
        mesh, SANDBOX3D_AUTHORING_SELECTION_VERTEX,
        source->selected_vertices, source->selected_vertex_count,
        desc.max_vertices, &next_vertex_bits, &next_vertex_words,
        &next_vertices, &next_vertex_capacity, &next_vertex_count);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = sandbox3d_authoring_selection_build_resized(
        mesh, SANDBOX3D_AUTHORING_SELECTION_EDGE,
        source->selected_edges, source->selected_edge_count,
        desc.max_edges, &next_edge_bits, &next_edge_words,
        &next_edges, &next_edge_capacity, &next_edge_count);
    if (result != HENKA_SUCCESS)
    {
        henka_free(next_vertex_bits);
        henka_free(next_vertices);
        return result;
    }
    result = sandbox3d_authoring_selection_build_resized(
        mesh, SANDBOX3D_AUTHORING_SELECTION_FACE,
        source->selected_faces, source->selected_face_count,
        desc.max_faces, &next_face_bits, &next_face_words,
        &next_faces, &next_face_capacity, &next_face_count);
    if (result != HENKA_SUCCESS)
    {
        henka_free(next_vertex_bits);
        henka_free(next_vertices);
        henka_free(next_edge_bits);
        henka_free(next_edges);
        return result;
    }

    if (source == object) sandbox3d_authoring_release_selection_buffers(object);
    object->selected_vertex_bits = next_vertex_bits;
    object->selected_vertex_word_count = next_vertex_words;
    object->selected_vertex_slot_capacity = desc.max_vertices;
    object->selected_vertices = next_vertices;
    object->selected_vertex_capacity = next_vertex_capacity;
    object->selected_vertex_count = next_vertex_count;
    object->selected_edge_bits = next_edge_bits;
    object->selected_edge_word_count = next_edge_words;
    object->selected_edge_slot_capacity = desc.max_edges;
    object->selected_edges = next_edges;
    object->selected_edge_capacity = next_edge_capacity;
    object->selected_edge_count = next_edge_count;
    object->selected_face_bits = next_face_bits;
    object->selected_face_word_count = next_face_words;
    object->selected_face_slot_capacity = desc.max_faces;
    object->selected_faces = next_faces;
    object->selected_face_capacity = next_face_capacity;
    object->selected_face_count = next_face_count;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_resize_selection_for_mesh(
    sandbox3d_authoring_object* object, const henka_authoring_mesh* mesh)
{
    return sandbox3d_authoring_build_selection_for_mesh(object, object, mesh);
}

static uint32_t* sandbox3d_authoring_selected_ids(
    sandbox3d_authoring_object* object,
    size_t* out_count)
{
    if (out_count != NULL) *out_count = 0U;
    if (object == NULL || out_count == NULL)
    {
        return NULL;
    }
    switch (object->selection_mode)
    {
        case SANDBOX3D_AUTHORING_SELECTION_VERTEX:
            *out_count = object->selected_vertex_count;
            return object->selected_vertices;
        case SANDBOX3D_AUTHORING_SELECTION_EDGE:
            *out_count = object->selected_edge_count;
            return object->selected_edges;
        case SANDBOX3D_AUTHORING_SELECTION_FACE:
        default:
            *out_count = object->selected_face_count;
            return object->selected_faces;
    }
}

static const uint32_t* sandbox3d_authoring_selected_ids_const(
    const sandbox3d_authoring_object* object,
    size_t* out_count)
{
    return sandbox3d_authoring_selected_ids((sandbox3d_authoring_object*)object, out_count);
}

static bool sandbox3d_authoring_component_selected(
    const sandbox3d_authoring_object* object,
    uint32_t id)
{
    if (object == NULL)
    {
        return false;
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        return sandbox3d_authoring_selection_contains(
            object->mesh, object->selection_mode,
            object->selected_vertex_bits,
            object->selected_vertex_word_count,
            id);
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return sandbox3d_authoring_selection_contains(
            object->mesh, object->selection_mode,
            object->selected_edge_bits,
            object->selected_edge_word_count,
            id);
    }
    return sandbox3d_authoring_selection_contains(
        object->mesh, object->selection_mode,
        object->selected_face_bits,
        object->selected_face_word_count,
        id);
}

static void sandbox3d_authoring_remove_invalid_component_selection(
    sandbox3d_authoring_object* object)
{
    uint32_t* ids;
    uint64_t* bits;
    size_t word_count;
    size_t* count;
    size_t prior_count;
    const uint32_t prior_active_id = object != NULL
        ? object->active_component_id
        : HENKA_AUTHORING_INVALID_ID;
    const henka_authoring_face_id prior_selected_face = object != NULL
        ? object->selected_face
        : HENKA_AUTHORING_INVALID_ID;
    size_t index;
    size_t write_index = 0U;

    if (object == NULL)
    {
        return;
    }
    ids = sandbox3d_authoring_selected_ids(object, &index);
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        bits = object->selected_vertex_bits;
        word_count = object->selected_vertex_word_count;
        count = &object->selected_vertex_count;
    }
    else if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        bits = object->selected_edge_bits;
        word_count = object->selected_edge_word_count;
        count = &object->selected_edge_count;
    }
    else
    {
        bits = object->selected_face_bits;
        word_count = object->selected_face_word_count;
        count = &object->selected_face_count;
    }
    prior_count = *count;
    sandbox3d_authoring_selection_clear(bits, word_count, count);
    if (ids == NULL)
    {
        return;
    }
    for (index = 0U; index < prior_count; ++index)
    {
        size_t physical_slot;
        if (sandbox3d_authoring_component_slot(
                object->mesh,
                object->selection_mode,
                ids[index],
                &physical_slot) == HENKA_SUCCESS &&
            physical_slot / 64U < word_count)
        {
            ids[write_index++] = ids[index];
            bits[physical_slot / 64U] |=
                UINT64_C(1) << (physical_slot % 64U);
        }
    }
    *count = write_index;
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        object->selected_face = prior_selected_face != HENKA_AUTHORING_INVALID_ID &&
                henka_authoring_mesh_get_face(object->mesh, prior_selected_face) != NULL
            ? prior_selected_face
            : write_index > 0U
                ? (henka_authoring_face_id)ids[0U]
                : HENKA_AUTHORING_INVALID_ID;
    }
    if (!sandbox3d_authoring_component_selected(object, prior_active_id))
    {
        object->active_component_id = write_index > 0U
            ? ids[0U]
            : HENKA_AUTHORING_INVALID_ID;
    }
    else
    {
        object->active_component_id = prior_active_id;
    }
}

static size_t sandbox3d_authoring_current_selection_slot_capacity(
    const sandbox3d_authoring_object* object)
{
    if (object == NULL)
    {
        return 0U;
    }
    switch (object->selection_mode)
    {
        case SANDBOX3D_AUTHORING_SELECTION_VERTEX:
            return object->selected_vertex_slot_capacity;
        case SANDBOX3D_AUTHORING_SELECTION_EDGE:
            return object->selected_edge_slot_capacity;
        case SANDBOX3D_AUTHORING_SELECTION_FACE:
        default:
            return object->selected_face_slot_capacity;
    }
}

static bool sandbox3d_authoring_current_component_active(
    const sandbox3d_authoring_object* object,
    uint32_t id)
{
    if (object == NULL || id == HENKA_AUTHORING_INVALID_ID)
    {
        return false;
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        return henka_authoring_mesh_get_vertex(object->mesh, id) != NULL;
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return henka_authoring_mesh_get_edge(object->mesh, id) != NULL;
    }
    return henka_authoring_mesh_get_face(object->mesh, id) != NULL;
}

/* Replaces only the active component store after the complete replacement is
 * prepared.  Selection operations are not mesh history entries, but they
 * still need an atomic failure boundary so allocation failure cannot erase a
 * valid user selection. */
static henka_result sandbox3d_authoring_replace_current_selection(
    sandbox3d_authoring_object* object,
    const uint32_t* ids,
    size_t count,
    uint32_t active_hint)
{
    uint64_t* next_bits = NULL;
    uint32_t* next_ids = NULL;
    uint64_t** old_bits;
    uint32_t** old_ids;
    size_t* old_word_count;
    size_t* old_slot_capacity;
    size_t* old_capacity;
    size_t* old_count;
    size_t slot_capacity;
    size_t word_count;
    size_t bit_bytes;
    size_t bytes;
    size_t index;
    uint32_t next_active = HENKA_AUTHORING_INVALID_ID;
    bool reuse_storage = false;

    if (object == NULL || (count > 0U && ids == NULL))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    slot_capacity = sandbox3d_authoring_current_selection_slot_capacity(object);
    if (!sandbox3d_authoring_selection_word_count(slot_capacity, &word_count) ||
        count > slot_capacity ||
        !henka_checked_size_multiply(word_count, sizeof(*next_bits), &bit_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }

    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        old_bits = &object->selected_vertex_bits;
        old_ids = &object->selected_vertices;
        old_word_count = &object->selected_vertex_word_count;
        old_slot_capacity = &object->selected_vertex_slot_capacity;
        old_capacity = &object->selected_vertex_capacity;
        old_count = &object->selected_vertex_count;
    }
    else if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        old_bits = &object->selected_edge_bits;
        old_ids = &object->selected_edges;
        old_word_count = &object->selected_edge_word_count;
        old_slot_capacity = &object->selected_edge_slot_capacity;
        old_capacity = &object->selected_edge_capacity;
        old_count = &object->selected_edge_count;
    }
    else
    {
        old_bits = &object->selected_face_bits;
        old_ids = &object->selected_faces;
        old_word_count = &object->selected_face_word_count;
        old_slot_capacity = &object->selected_face_slot_capacity;
        old_capacity = &object->selected_face_capacity;
        old_count = &object->selected_face_count;
    }

    for (index = 0U; index < count; ++index)
    {
        size_t physical_slot;
        const uint32_t id = ids[index];
        if (id == HENKA_AUTHORING_INVALID_ID ||
            (index > 0U && ids[index - 1U] >= id) ||
            !sandbox3d_authoring_current_component_active(object, id) ||
            sandbox3d_authoring_component_slot(
                object->mesh,
                object->selection_mode,
                id,
                &physical_slot) != HENKA_SUCCESS ||
            physical_slot >= slot_capacity || physical_slot / 64U >= word_count)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    reuse_storage = *old_bits != NULL && *old_word_count == word_count &&
        *old_slot_capacity == slot_capacity && count <= *old_capacity &&
        (count == 0U || *old_ids != NULL);
    if (reuse_storage)
    {
        next_bits = *old_bits;
        next_ids = *old_ids;
    }
    else
    {
        next_bits = henka_calloc(word_count, sizeof(*next_bits));
        if (next_bits == NULL)
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        if (count > 0U)
        {
            if (!henka_checked_size_multiply(count, sizeof(*next_ids), &bytes))
            {
                henka_free(next_bits);
                return HENKA_ERROR_LIMIT;
            }
            next_ids = henka_calloc(count, sizeof(*next_ids));
            if (next_ids == NULL)
            {
                henka_free(next_bits);
                return HENKA_ERROR_OUT_OF_MEMORY;
            }
        }
    }

    memset(next_bits, 0, bit_bytes);
    for (index = 0U; index < count; ++index)
    {
        size_t physical_slot;
        const uint32_t id = ids[index];
        (void)sandbox3d_authoring_component_slot(
            object->mesh, object->selection_mode, id, &physical_slot);
        next_ids[index] = id;
        next_bits[physical_slot / 64U] |=
            UINT64_C(1) << (physical_slot % 64U);
    }
    if (count > 0U)
    {
        next_active = sandbox3d_authoring_selection_contains(
            object->mesh,
            object->selection_mode,
            next_bits,
            word_count,
            active_hint)
            ? active_hint
            : next_ids[0U];
    }

    if (!reuse_storage)
    {
        sandbox3d_authoring_selection_destroy(old_bits, old_ids);
        *old_bits = next_bits;
        *old_ids = next_ids;
        *old_capacity = count;
    }
    *old_word_count = word_count;
    *old_slot_capacity = slot_capacity;
    *old_count = count;
    object->active_component_id = next_active;
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        object->selected_face = (henka_authoring_face_id)next_active;
    }
    return HENKA_SUCCESS;
}

static bool sandbox3d_authoring_current_selection_contains(
    const sandbox3d_authoring_object* object,
    uint32_t id)
{
    return sandbox3d_authoring_component_selected(object, id);
}

static henka_result sandbox3d_authoring_build_selection_set(
    sandbox3d_authoring_object* object,
    bool invert,
    const uint32_t* explicit_ids,
    size_t explicit_count)
{
    uint32_t* ids = NULL;
    size_t slot_capacity;
    size_t count = 0U;
    size_t slot;
    size_t bytes;
    henka_result result;

    if (object == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    slot_capacity = sandbox3d_authoring_current_selection_slot_capacity(object);
    if (slot_capacity == 0U ||
        !henka_checked_size_multiply(slot_capacity, sizeof(*ids), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    ids = henka_calloc(slot_capacity, sizeof(*ids));
    if (ids == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (explicit_ids != NULL)
    {
        if (explicit_count > slot_capacity)
        {
            henka_free(ids);
            return HENKA_ERROR_LIMIT;
        }
        if (explicit_count > 0U)
        {
            memcpy(ids, explicit_ids, explicit_count * sizeof(*ids));
        }
        count = explicit_count;
    }
    else
    {
        for (slot = 0U; slot < slot_capacity; ++slot)
        {
            uint32_t id = HENKA_AUTHORING_INVALID_ID;
            size_t insert;
            if (sandbox3d_authoring_component_id_at(
                    object->mesh,
                    object->selection_mode,
                    slot,
                    &id) != HENKA_SUCCESS)
            {
                continue;
            }
            if (invert &&
                sandbox3d_authoring_current_selection_contains(object, id))
            {
                continue;
            }
            insert = count;
            while (insert > 0U && ids[insert - 1U] > id)
            {
                ids[insert] = ids[insert - 1U];
                --insert;
            }
            ids[insert] = id;
            ++count;
        }
    }
    result = sandbox3d_authoring_replace_current_selection(
        object, ids, count, object->active_component_id);
    henka_free(ids);
    return result;
}

henka_result sandbox3d_authoring_object_select_all_components(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_build_selection_set(object, false, NULL, 0U);
}

henka_result sandbox3d_authoring_object_select_none_components(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_replace_current_selection(
        object, NULL, 0U, HENKA_AUTHORING_INVALID_ID);
}

henka_result sandbox3d_authoring_object_invert_component_selection(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_build_selection_set(object, true, NULL, 0U);
}

henka_result sandbox3d_authoring_object_shrink_component_selection(
    sandbox3d_authoring_object* object)
{
    const uint32_t* selected_ids;
    uint32_t* retained_ids = NULL;
    size_t selected_count = 0U;
    size_t retained_count = 0U;
    size_t index;
    size_t bytes;
    henka_result result;

    if (object == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(selected_count, sizeof(*retained_ids), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    retained_ids = henka_calloc(selected_count, sizeof(*retained_ids));
    if (retained_ids == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        const uint32_t id = selected_ids[index];
        bool keep = true;
        if (!sandbox3d_authoring_current_component_active(object, id))
        {
            henka_free(retained_ids);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        {
            const size_t edge_count = henka_authoring_mesh_get_vertex_edge_count(object->mesh, id);
            size_t edge_index;
            for (edge_index = 0U; edge_index < edge_count; ++edge_index)
            {
                henka_authoring_edge_id edge_id;
                const henka_authoring_edge* edge;
                uint32_t neighbor;
                if (henka_authoring_mesh_get_vertex_edge_at(object->mesh, id, edge_index, &edge_id) != HENKA_SUCCESS ||
                    (edge = henka_authoring_mesh_get_edge(object->mesh, edge_id)) == NULL)
                {
                    henka_free(retained_ids);
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                neighbor = edge->vertices[0] == id ? edge->vertices[1] : edge->vertices[0];
                if (!sandbox3d_authoring_current_selection_contains(object, neighbor))
                {
                    keep = false;
                    break;
                }
            }
        }
        else if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(object->mesh, id);
            size_t endpoint_index;
            if (edge == NULL)
            {
                henka_free(retained_ids);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (endpoint_index = 0U; endpoint_index < 2U && keep; ++endpoint_index)
            {
                const size_t edge_count = henka_authoring_mesh_get_vertex_edge_count(
                    object->mesh, edge->vertices[endpoint_index]);
                size_t edge_index;
                for (edge_index = 0U; edge_index < edge_count; ++edge_index)
                {
                    henka_authoring_edge_id neighbor_id;
                    if (henka_authoring_mesh_get_vertex_edge_at(
                            object->mesh, edge->vertices[endpoint_index], edge_index, &neighbor_id) != HENKA_SUCCESS)
                    {
                        henka_free(retained_ids);
                        return HENKA_ERROR_INVALID_ARGUMENT;
                    }
                    if (neighbor_id != id && !sandbox3d_authoring_current_selection_contains(object, neighbor_id))
                    {
                        keep = false;
                        break;
                    }
                }
            }
        }
        else
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(object->mesh, id);
            size_t edge_index;
            if (face == NULL)
            {
                henka_free(retained_ids);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (edge_index = 0U; edge_index < face->corner_count; ++edge_index)
            {
                const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                    object->mesh, face->edges[edge_index]);
                henka_authoring_face_id other_face = HENKA_AUTHORING_INVALID_ID;
                size_t face_index;
                if (edge == NULL || edge->face_count != 2U)
                {
                    keep = false;
                    break;
                }
                for (face_index = 0U; face_index < edge->face_count; ++face_index)
                {
                    if (edge->faces[face_index] != id)
                    {
                        other_face = edge->faces[face_index];
                        break;
                    }
                }
                if (!sandbox3d_authoring_current_selection_contains(object, other_face))
                {
                    keep = false;
                    break;
                }
            }
        }
        if (keep)
        {
            retained_ids[retained_count++] = id;
        }
    }
    result = sandbox3d_authoring_replace_current_selection(
        object, retained_ids, retained_count, object->active_component_id);
    henka_free(retained_ids);
    return result;
}

static void sandbox3d_authoring_destroy_component_selection_snapshot(
    sandbox3d_authoring_component_selection_snapshot* snapshot)
{
    if (snapshot == NULL)
    {
        return;
    }
    henka_free(snapshot->ids);
    memset(snapshot, 0, sizeof(*snapshot));
}

static henka_result sandbox3d_authoring_capture_component_selection_snapshot(
    const sandbox3d_authoring_object* object,
    sandbox3d_authoring_component_selection_snapshot* out_snapshot)
{
    sandbox3d_authoring_component_selection_snapshot next = {0};
    const uint32_t* ids;
    size_t count = 0U;
    size_t bytes = 0U;

    if (object == NULL || out_snapshot == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    ids = sandbox3d_authoring_selected_ids_const(object, &count);
    next.mode = object->selection_mode;
    next.active_component_id = object->active_component_id;
    next.count = count;
    if (count > 0U)
    {
        if (!henka_checked_size_multiply(count, sizeof(*next.ids), &bytes))
        {
            return HENKA_ERROR_LIMIT;
        }
        next.ids = henka_malloc(bytes);
        if (next.ids == NULL)
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        memcpy(next.ids, ids, bytes);
    }
    next.valid = true;
    sandbox3d_authoring_destroy_component_selection_snapshot(out_snapshot);
    *out_snapshot = next;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_restore_component_selection_snapshot(
    sandbox3d_authoring_object* object,
    const sandbox3d_authoring_component_selection_snapshot* snapshot)
{
    henka_result result;
    if (object == NULL || snapshot == NULL || !snapshot->valid)
    {
        return HENKA_SUCCESS;
    }
    object->selection_mode = snapshot->mode;
    result = sandbox3d_authoring_replace_current_selection(
        object,
        snapshot->ids,
        snapshot->count,
        snapshot->active_component_id);
    if (result == HENKA_SUCCESS)
    {
        object->active_component_id = snapshot->count > 0U
            ? object->active_component_id
            : HENKA_AUTHORING_INVALID_ID;
    }
    return result;
}

static henka_result sandbox3d_authoring_capture_component_selection_history_slot(
    sandbox3d_authoring_object* object,
    size_t index)
{
    if (object == NULL || object->component_selection_history == NULL ||
        index >= object->selection_history_capacity)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_authoring_capture_component_selection_snapshot(
        object, &object->component_selection_history[index]);
}

static void sandbox3d_authoring_clear_component_selection_history(
    sandbox3d_authoring_object* object)
{
    size_t index;
    if (object == NULL || object->component_selection_history == NULL)
    {
        return;
    }
    for (index = 0U; index < object->selection_history_capacity; ++index)
    {
        sandbox3d_authoring_destroy_component_selection_snapshot(
            &object->component_selection_history[index]);
    }
}

/* Keep both editor histories in lockstep with the core mesh snapshots.
 * Reserve their next slot before a geometry checkpoint can publish. */
static henka_result sandbox3d_authoring_reserve_selection_history(
    sandbox3d_authoring_object* object,size_t required)
{
    if (object->history_steps && required>object->history_steps)
        required=object->history_steps;
    if (required<=object->selection_history_capacity) return HENKA_SUCCESS;
    const size_t face_max=SIZE_MAX/sizeof(*object->selection_history);
    const size_t component_max=SIZE_MAX/sizeof(*object->component_selection_history);
    size_t maximum=face_max<component_max?face_max:component_max;
    if (object->history_steps && object->history_steps<maximum)
        maximum=object->history_steps;
    const size_t initial=maximum<8U?maximum:8U;
    size_t capacity;
    if (!henka_checked_capacity(object->selection_history_capacity,required,
            initial,maximum,&capacity)) return HENKA_ERROR_LIMIT;
    henka_authoring_face_id* faces=henka_calloc(capacity,sizeof(*faces));
    sandbox3d_authoring_component_selection_snapshot* components=
        henka_calloc(capacity,sizeof(*components));
    if (!faces || !components)
    {
        henka_free(faces);
        henka_free(components);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (object->selection_history_count)
    {
        memcpy(faces,object->selection_history,
            object->selection_history_count*sizeof(*faces));
        memcpy(components,object->component_selection_history,
            object->selection_history_count*sizeof(*components));
    }
    henka_free(object->selection_history);
    henka_free(object->component_selection_history);
    object->selection_history=faces;
    object->component_selection_history=components;
    object->selection_history_capacity=capacity;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_prepare_selection_checkpoint(
    sandbox3d_authoring_object* object)
{
    size_t required;
    if (!henka_checked_size_add(object->selection_history_cursor,2U,&required))
        return HENKA_ERROR_LIMIT;
    return sandbox3d_authoring_reserve_selection_history(object,required);
}

static void sandbox3d_authoring_reset_selection_history(sandbox3d_authoring_object* object)
{
    if (object == NULL || object->selection_history == NULL || object->selection_history_capacity == 0U)
    {
        return;
    }
    sandbox3d_authoring_clear_component_selection_history(object);
    object->selection_history_count = 1U;
    object->selection_history_cursor = 0U;
    object->selection_history[0] = object->selected_face;
}

static void sandbox3d_authoring_commit_selection_history(
    sandbox3d_authoring_object* object,
    henka_authoring_face_id selected_before,
    henka_authoring_face_id selected_after)
{
    if (object == NULL || object->selection_history == NULL || object->selection_history_capacity == 0U)
    {
        return;
    }
    if (object->selection_history_capacity == 1U)
    {
        object->selection_history[0] = selected_after;
        object->selection_history_count = 1U;
        object->selection_history_cursor = 0U;
        sandbox3d_authoring_destroy_component_selection_snapshot(
            &object->component_selection_history[0U]);
        return;
    }
    object->selection_history[object->selection_history_cursor] = selected_before;
    for (size_t index = object->selection_history_cursor + 1U;
         index < object->selection_history_count;
         ++index)
    {
        sandbox3d_authoring_destroy_component_selection_snapshot(
            &object->component_selection_history[index]);
    }
    object->selection_history_count = object->selection_history_cursor + 1U;
    if (object->selection_history_count >= object->selection_history_capacity)
    {
        sandbox3d_authoring_destroy_component_selection_snapshot(
            &object->component_selection_history[0U]);
        memmove(
            object->selection_history,
            object->selection_history + 1U,
            (object->selection_history_count - 1U) * sizeof(*object->selection_history));
        memmove(
            object->component_selection_history,
            object->component_selection_history + 1U,
            (object->selection_history_count - 1U) *
                sizeof(*object->component_selection_history));
        --object->selection_history_count;
        /* memmove transferred ownership; the vacated tail is an alias,
         * not another owned component snapshot. */
        object->component_selection_history[object->selection_history_count]=
            (sandbox3d_authoring_component_selection_snapshot){0};
        if (object->selection_history_cursor > 0U)
        {
            --object->selection_history_cursor;
        }
    }
    ++object->selection_history_cursor;
    object->selection_history[object->selection_history_cursor] = selected_after;
    object->selection_history_count = object->selection_history_cursor + 1U;
    sandbox3d_authoring_destroy_component_selection_snapshot(
        &object->component_selection_history[object->selection_history_cursor]);
}

typedef struct sandbox3d_authoring_face_selection_plan
{
    uint64_t* bits;
    uint32_t* ids;
    size_t word_count;
    size_t slot_capacity;
    size_t capacity;
    size_t count;
    henka_authoring_face_id selected_face;
    uint32_t active_component_id;
    bool ready;
} sandbox3d_authoring_face_selection_plan;

static void sandbox3d_authoring_repair_selected_face_identity(
    sandbox3d_authoring_object* object,
    henka_authoring_face_id preferred_face,
    bool allow_fallback)
{
    henka_authoring_face_id repaired_face = preferred_face;
    if (object == NULL || object->mesh == NULL)
    {
        return;
    }
    if (henka_authoring_mesh_get_face(object->mesh, repaired_face) == NULL)
    {
        repaired_face = HENKA_AUTHORING_INVALID_ID;
        if (allow_fallback)
        {
            const henka_authoring_mesh_desc desc =
                henka_authoring_mesh_get_desc(object->mesh);
            size_t face_slot;
            for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
            {
                henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
                if (henka_authoring_mesh_get_face_id_at(
                        object->mesh, face_slot, &face_id) == HENKA_SUCCESS)
                {
                    repaired_face = face_id;
                    break;
                }
            }
        }
    }
    object->selected_face = repaired_face;
}

static void sandbox3d_authoring_destroy_face_selection_plan(
    sandbox3d_authoring_face_selection_plan* plan)
{
    if (plan == NULL)
    {
        return;
    }
    henka_free(plan->bits);
    henka_free(plan->ids);
    memset(plan, 0, sizeof(*plan));
}

/* Build all allocation-owning selection state before a mesh replacement is
 * committed.  The resulting plan is also the transactional snapshot for the
 * face selection store: no allocation or fallible repair is needed after the
 * candidate becomes authoritative. */
static henka_result sandbox3d_authoring_prepare_selection_repair(
    sandbox3d_authoring_object* object,
    const henka_authoring_mesh* candidate,
    henka_authoring_face_id selected_after,
    bool allow_fallback,
    sandbox3d_authoring_face_selection_plan* plan)
{
    henka_authoring_mesh_desc candidate_desc;
    henka_authoring_face_id desired_face = HENKA_AUTHORING_INVALID_ID;
    size_t candidate_word_count;
    size_t face_slot;
    henka_result result;

    if (plan == NULL || object == NULL || candidate == NULL ||
        !henka_authoring_mesh_validate(candidate))
    {
        HENKA_LOG_ERROR("authoring selection repair received an invalid candidate");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    candidate_desc = henka_authoring_mesh_get_desc(candidate);
    memset(plan, 0, sizeof(*plan));
    if (object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return HENKA_SUCCESS;
    }

    if (object->selected_face_count > object->selected_face_capacity ||
        (object->selected_face_count > 0U && object->selected_faces == NULL) ||
        !sandbox3d_authoring_selection_word_count(
            candidate_desc.max_faces, &candidate_word_count))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    plan->word_count = candidate_word_count;
    plan->slot_capacity = candidate_desc.max_faces;

    if (henka_authoring_mesh_get_face(candidate, selected_after) != NULL)
    {
        desired_face = selected_after;
    }
    else if (henka_authoring_mesh_get_face(
                 candidate, object->selected_face) != NULL)
    {
        desired_face = object->selected_face;
    }
    else if (allow_fallback)
    {
        for (face_slot = 0U; face_slot < candidate_desc.max_faces; ++face_slot)
        {
            if (henka_authoring_mesh_get_face_id_at(
                    candidate, face_slot, &desired_face) == HENKA_SUCCESS)
            {
                break;
            }
        }
    }

    if (selected_after == HENKA_AUTHORING_INVALID_ID &&
        object->selected_face == HENKA_AUTHORING_INVALID_ID &&
        object->selected_face_count == 0U && !allow_fallback)
    {
        return HENKA_SUCCESS;
    }

    result = sandbox3d_authoring_selection_build_resized(
        candidate,
        SANDBOX3D_AUTHORING_SELECTION_FACE,
        object->selected_faces,
        object->selected_face_count,
        candidate_desc.max_faces,
        &plan->bits,
        &plan->word_count,
        &plan->ids,
        &plan->capacity,
        &plan->count);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    if (desired_face != HENKA_AUTHORING_INVALID_ID &&
        !sandbox3d_authoring_selection_contains(
            candidate,
            SANDBOX3D_AUTHORING_SELECTION_FACE,
            plan->bits,
            plan->word_count,
            desired_face))
    {
        result = sandbox3d_authoring_selection_add(
            candidate,
            SANDBOX3D_AUTHORING_SELECTION_FACE,
            plan->bits,
            plan->word_count,
            plan->slot_capacity,
            &plan->ids,
            &plan->capacity,
            &plan->count,
            desired_face);
        if (result != HENKA_SUCCESS)
        {
            sandbox3d_authoring_destroy_face_selection_plan(plan);
            return result;
        }
    }
    plan->selected_face = desired_face;
    plan->active_component_id = sandbox3d_authoring_selection_contains(
            candidate,
            SANDBOX3D_AUTHORING_SELECTION_FACE,
            plan->bits,
            plan->word_count,
            object->active_component_id)
        ? object->active_component_id
        : plan->count > 0U ? plan->ids[0U] : HENKA_AUTHORING_INVALID_ID;
    plan->ready = true;
    return HENKA_SUCCESS;
}

static void sandbox3d_authoring_commit_face_selection_plan(
    sandbox3d_authoring_object* object,
    sandbox3d_authoring_face_selection_plan* plan)
{
    uint64_t* old_bits;
    uint32_t* old_ids;
    if (object == NULL || plan == NULL || !plan->ready)
    {
        return;
    }
    old_bits = object->selected_face_bits;
    old_ids = object->selected_faces;
    object->selected_face_bits = plan->bits;
    object->selected_face_word_count = plan->word_count;
    object->selected_face_slot_capacity = plan->slot_capacity;
    object->selected_faces = plan->ids;
    object->selected_face_capacity = plan->capacity;
    object->selected_face_count = plan->count;
    object->selected_face = plan->selected_face;
    object->active_component_id = plan->active_component_id;
    plan->bits = NULL;
    plan->ids = NULL;
    plan->ready = false;
    henka_free(old_bits);
    henka_free(old_ids);
}

/* Only capacity-changing domains need replacement storage. The existing
 * face plan may already own the face domain (including an explicit result
 * selection), so prepare the remaining domains without touching live
 * membership or history. Every allocation precedes geometry publication. */
typedef struct sandbox3d_authoring_component_resize_plan
{
    uint64_t* bits;
    uint32_t* ids;
    size_t word_count;
    size_t slot_capacity;
    size_t id_capacity;
    size_t count;
    bool ready;
} sandbox3d_authoring_component_resize_plan;

typedef struct sandbox3d_authoring_selection_resize_plan
{
    sandbox3d_authoring_component_resize_plan vertices;
    sandbox3d_authoring_component_resize_plan edges;
    sandbox3d_authoring_component_resize_plan faces;
} sandbox3d_authoring_selection_resize_plan;

static void sandbox3d_authoring_destroy_component_resize_plan(
    sandbox3d_authoring_component_resize_plan* plan)
{
    henka_free(plan->bits);
    henka_free(plan->ids);
    memset(plan, 0, sizeof(*plan));
}

static void sandbox3d_authoring_destroy_selection_resize_plan(
    sandbox3d_authoring_selection_resize_plan* plan)
{
    sandbox3d_authoring_destroy_component_resize_plan(&plan->vertices);
    sandbox3d_authoring_destroy_component_resize_plan(&plan->edges);
    sandbox3d_authoring_destroy_component_resize_plan(&plan->faces);
}

static henka_result sandbox3d_authoring_prepare_component_resize(
    const henka_authoring_mesh* candidate, sandbox3d_authoring_selection_mode mode,
    const uint32_t* ids, size_t count, size_t old_slots, size_t new_slots,
    sandbox3d_authoring_component_resize_plan* plan)
{
    if (old_slots == new_slots) return HENKA_SUCCESS;
    const henka_result result = sandbox3d_authoring_selection_build_resized(
        candidate, mode, ids, count, new_slots, &plan->bits, &plan->word_count,
        &plan->ids, &plan->id_capacity, &plan->count);
    if (result == HENKA_SUCCESS)
    {
        plan->slot_capacity = new_slots;
        plan->ready = true;
    }
    return result;
}

static henka_result sandbox3d_authoring_prepare_selection_resize(
    const sandbox3d_authoring_object* object, const henka_authoring_mesh* candidate,
    bool face_prepared, sandbox3d_authoring_selection_resize_plan* plan)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(candidate);
    henka_result result = HENKA_SUCCESS;
    if (!plan->vertices.ready)
        result = sandbox3d_authoring_prepare_component_resize(
            candidate, SANDBOX3D_AUTHORING_SELECTION_VERTEX,
            object->selected_vertices, object->selected_vertex_count,
            object->selected_vertex_slot_capacity, desc.max_vertices, &plan->vertices);
    if (result == HENKA_SUCCESS && !plan->edges.ready)
        result = sandbox3d_authoring_prepare_component_resize(
            candidate, SANDBOX3D_AUTHORING_SELECTION_EDGE,
            object->selected_edges, object->selected_edge_count,
            object->selected_edge_slot_capacity, desc.max_edges, &plan->edges);
    if (result == HENKA_SUCCESS && !face_prepared)
        result = sandbox3d_authoring_prepare_component_resize(
            candidate, SANDBOX3D_AUTHORING_SELECTION_FACE,
            object->selected_faces, object->selected_face_count,
            object->selected_face_slot_capacity, desc.max_faces, &plan->faces);
    if (result != HENKA_SUCCESS) sandbox3d_authoring_destroy_selection_resize_plan(plan);
    return result;
}

static void sandbox3d_authoring_commit_component_resize(
    sandbox3d_authoring_component_resize_plan* plan, uint64_t** bits,
    size_t* word_count, size_t* slot_capacity, uint32_t** ids,
    size_t* id_capacity, size_t* count)
{
    if (!plan->ready) return;
    sandbox3d_authoring_selection_destroy(bits, ids);
    *bits = plan->bits;
    *word_count = plan->word_count;
    *slot_capacity = plan->slot_capacity;
    *ids = plan->ids;
    *id_capacity = plan->id_capacity;
    *count = plan->count;
    memset(plan, 0, sizeof(*plan));
}

static void sandbox3d_authoring_commit_selection_resize(
    sandbox3d_authoring_object* object, sandbox3d_authoring_selection_resize_plan* plan)
{
    sandbox3d_authoring_commit_component_resize(&plan->vertices,
        &object->selected_vertex_bits, &object->selected_vertex_word_count,
        &object->selected_vertex_slot_capacity, &object->selected_vertices,
        &object->selected_vertex_capacity, &object->selected_vertex_count);
    sandbox3d_authoring_commit_component_resize(&plan->edges,
        &object->selected_edge_bits, &object->selected_edge_word_count,
        &object->selected_edge_slot_capacity, &object->selected_edges,
        &object->selected_edge_capacity, &object->selected_edge_count);
    sandbox3d_authoring_commit_component_resize(&plan->faces,
        &object->selected_face_bits, &object->selected_face_word_count,
        &object->selected_face_slot_capacity, &object->selected_faces,
        &object->selected_face_capacity, &object->selected_face_count);
}

static henka_result sandbox3d_authoring_restore_selection_history(
    sandbox3d_authoring_object* object)
{
    sandbox3d_authoring_face_selection_plan plan = {0};
    henka_result result;
    if (object == NULL || object->selection_history == NULL ||
        object->selection_history_cursor >= object->selection_history_count)
    {
        return HENKA_SUCCESS;
    }
    if (object->component_selection_history != NULL &&
        object->component_selection_history[object->selection_history_cursor].valid)
    {
        result = sandbox3d_authoring_restore_component_selection_snapshot(
            object,
            &object->component_selection_history[object->selection_history_cursor]);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        return HENKA_SUCCESS;
    }
    if (object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        object->selected_face = object->selection_history[object->selection_history_cursor];
        sandbox3d_authoring_remove_invalid_component_selection(object);
        sandbox3d_authoring_repair_selected_face_identity(object, object->selected_face, true);
        return HENKA_SUCCESS;
    }
    result = sandbox3d_authoring_prepare_selection_repair(
        object,
        object->mesh,
        object->selection_history[object->selection_history_cursor],
        true,
        &plan);
    if (result != HENKA_SUCCESS)
    {
        sandbox3d_authoring_destroy_face_selection_plan(&plan);
        return result;
    }
    sandbox3d_authoring_commit_face_selection_plan(object, &plan);
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_publish_prepared_candidate(
    sandbox3d_authoring_object* object,
    henka_authoring_mesh* candidate,
    bool checkpoint_history,
    bool selection_prepared,
    henka_authoring_face_id selected_after)
{
    henka_mesh* candidate_render = NULL;
    henka_mesh* old_scene_mesh = NULL;
    sandbox3d_authoring_face_selection_plan selection_plan = {0};
    sandbox3d_authoring_selection_resize_plan resize_plan = {0};
    uint64_t next_geometry_revision = 0U;
    henka_bounds candidate_bounds = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    henka_bounds old_bounds;
    henka_physics_collider_desc old_collider = {0};
    bool had_old_bounds;
    bool had_old_collider;
    const bool allow_selection_fallback = object != NULL &&
        (object->selected_face != HENKA_AUTHORING_INVALID_ID ||
         object->selected_face_count > 0U ||
         selected_after != HENKA_AUTHORING_INVALID_ID);
    const henka_authoring_face_id selected_before = object != NULL
        ? object->selected_face
        : HENKA_AUTHORING_INVALID_ID;
    henka_result result;

    if (object && (object->preview_is_skin || sandbox3d_authoring_object_has_weight_edit(object)))
        return HENKA_ERROR_INVALID_STATE;
    if (object == NULL || candidate == NULL ||
        !henka_scene_is_entity_valid(object->scene, object->entity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    /* Mesh and bounds are published through separate scene mutators.  Preflight
     * enough bounded watermark headroom for the forward pair and the matching
     * rollback pair before the first visible mutation. */
    if (!henka_scene_has_render_revision_capacity(object->scene, 4U))
    {
        return HENKA_ERROR_LIMIT;
    }
    result = sandbox3d_authoring_next_geometry_revision(
        object, &next_geometry_revision);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (checkpoint_history)
    {
        result=sandbox3d_authoring_prepare_selection_checkpoint(object);
        if (result!=HENKA_SUCCESS) return result;
    }
    result = sandbox3d_authoring_evaluate_render(object, candidate,
        &candidate_render, &candidate_bounds);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (henka_scene_get_entity_mesh(object->scene, object->entity, &old_scene_mesh) != HENKA_SUCCESS)
    {
        henka_mesh_destroy(candidate_render);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!selection_prepared)
    {
        result = sandbox3d_authoring_prepare_selection_repair(
            object, candidate, selected_after, allow_selection_fallback, &selection_plan);
    }
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_prepare_selection_resize(
            object, candidate, selection_plan.ready, &resize_plan);
    if (result != HENKA_SUCCESS)
    {
        henka_mesh_destroy(candidate_render);
        sandbox3d_authoring_destroy_face_selection_plan(&selection_plan);
        sandbox3d_authoring_destroy_selection_resize_plan(&resize_plan);
        return result;
    }
    had_old_bounds = henka_scene_get_entity_local_bounds(
        object->scene, object->entity, &old_bounds) == HENKA_SUCCESS;
    had_old_collider = sandbox3d_authoring_get_physics_collider(object, &old_collider) == HENKA_SUCCESS &&
        object->physics_world != NULL && object->physics_body != HENKA_INVALID_PHYSICS_BODY_ID;
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_mesh(object->scene, object->entity, candidate_render);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_local_bounds(object->scene, object->entity, candidate_bounds);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_set_physics_bounds(object, &candidate_bounds);
    }
    if (result != HENKA_SUCCESS)
    {
        (void)henka_scene_set_entity_mesh(object->scene, object->entity, old_scene_mesh);
        if (had_old_bounds) (void)henka_scene_set_entity_local_bounds(object->scene, object->entity, old_bounds);
        else (void)henka_scene_clear_entity_local_bounds(object->scene, object->entity);
        if (had_old_collider) sandbox3d_authoring_restore_physics_collider(object, &old_collider);
        henka_mesh_destroy(candidate_render);
        sandbox3d_authoring_destroy_face_selection_plan(&selection_plan);
        sandbox3d_authoring_destroy_selection_resize_plan(&resize_plan);
        return result;
    }
    if (checkpoint_history)
    {
        result = henka_authoring_mesh_history_checkpoint(object->history, candidate);
        if (result != HENKA_SUCCESS)
        {
            (void)henka_scene_set_entity_mesh(object->scene, object->entity, old_scene_mesh);
            if (had_old_bounds) (void)henka_scene_set_entity_local_bounds(object->scene, object->entity, old_bounds);
            else (void)henka_scene_clear_entity_local_bounds(object->scene, object->entity);
            if (had_old_collider) sandbox3d_authoring_restore_physics_collider(object, &old_collider);
            henka_mesh_destroy(candidate_render);
            sandbox3d_authoring_destroy_face_selection_plan(&selection_plan);
            sandbox3d_authoring_destroy_selection_resize_plan(&resize_plan);
            return result;
        }
    }
    {
        henka_authoring_mesh* old_mesh = object->mesh;
        henka_mesh* old_render_mesh = object->render_mesh;
        object->mesh = candidate;
        object->render_mesh = candidate_render;
        object->geometry_revision = next_geometry_revision;
        sandbox3d_authoring_commit_selection_resize(object, &resize_plan);
        if (selection_plan.ready)
        {
            sandbox3d_authoring_commit_face_selection_plan(object, &selection_plan);
        }
        else if (!selection_prepared)
        {
            object->selected_face = selected_after;
            sandbox3d_authoring_remove_invalid_component_selection(object);
            sandbox3d_authoring_repair_selected_face_identity(
                object, object->selected_face, allow_selection_fallback);
        }
        henka_authoring_mesh_destroy(old_mesh);
        henka_mesh_destroy(old_render_mesh);
    }
    if (checkpoint_history)
    {
        sandbox3d_authoring_commit_selection_history(
            object, selected_before, object->selected_face);
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_publish_candidate(
    sandbox3d_authoring_object* object,
    henka_authoring_mesh* candidate,
    bool checkpoint_history,
    henka_authoring_face_id selected_after)
{
    return sandbox3d_authoring_publish_prepared_candidate(
        object, candidate, checkpoint_history, false, selected_after);
}

static henka_result sandbox3d_authoring_cancel_preview_internal(
    sandbox3d_authoring_object* object)
{
    henka_result result = HENKA_SUCCESS;

    if (object == NULL || !object->preview_active)
    {
        return object == NULL ? HENKA_ERROR_INVALID_ARGUMENT : HENKA_SUCCESS;
    }
    if (object->scene != NULL &&
        henka_scene_is_entity_valid(object->scene, object->entity))
    {
        if (!henka_scene_has_render_revision_capacity(object->scene, 2U))
        {
            return HENKA_ERROR_LIMIT;
        }
        result = henka_scene_set_entity_mesh(
            object->scene, object->entity, object->render_mesh);
        if (result == HENKA_SUCCESS)
        {
            result = object->preview_had_bounds
                ? henka_scene_set_entity_local_bounds(
                    object->scene, object->entity, object->preview_previous_bounds)
                : henka_scene_clear_entity_local_bounds(object->scene, object->entity);
        }
        if (result == HENKA_SUCCESS && object->preview_had_collider)
        {
            sandbox3d_authoring_restore_physics_collider(
                object, &object->preview_previous_collider);
        }
    }
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    henka_authoring_mesh_destroy(object->preview_mesh);
    henka_mesh_destroy(object->preview_render_mesh);
    object->preview_active = false;
    object->joint_drag_preview=false;
    object->preview_is_modifier = false;
    object->preview_is_region = false;
    object->preview_modifier_recipe = (henka_authoring_modifier_recipe){0};
    object->preview_is_sculpt = false;
    object->preview_sculpt_symmetry_axes=0U;
    object->preview_is_skin = false;
    henka_skeleton_pose_destroy(&object->skin_preview_pose);
    henka_skeleton_pose_destroy(&object->skin_sample_scratch);
    object->animation_player=(henka_skeletal_player){0};
    object->animation_fraction_ms=0.0;
    object->preview_mesh = NULL;
    object->preview_render_mesh = NULL;
    object->preview_had_bounds = false;
    object->preview_previous_bounds = (henka_bounds){{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    object->preview_had_collider = false;
    object->preview_previous_collider = (henka_physics_collider_desc){0};
    object->preview_selected_face = HENKA_AUTHORING_INVALID_ID;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_replace_loaded_source(
    sandbox3d_authoring_object* object,
    henka_authoring_mesh* candidate,
    const henka_transform* project_transform, bool project_visible,
    const henka_material_asset* project_material_asset, const henka_material* project_material)
{
    henka_authoring_mesh_history* candidate_history = NULL;
    henka_mesh* candidate_render = NULL;
    henka_scene* prepared_scene = NULL;
    henka_scene* target_scene = NULL;
    bool scene_swapped = false;
    bool physics_changed = false;
    sandbox3d_authoring_face_selection_plan selection_plan = {0};
    uint64_t next_geometry_revision = 0U;
    henka_bounds candidate_bounds = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    henka_physics_collider_desc old_collider = {0};
    bool had_old_collider;
    const bool allow_selection_fallback = object != NULL &&
        (object->selected_face != HENKA_AUTHORING_INVALID_ID ||
         object->selected_face_count > 0U);
    henka_result result;

    if (object && (object->preview_is_skin || object->preview_active ||
        sandbox3d_authoring_object_has_weight_edit(object)))
        return HENKA_ERROR_INVALID_STATE;
    if (object == NULL || candidate == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_has_render_revision_capacity(object->scene, project_transform != NULL ? (project_material ? 6U : 5U) : 4U))
    {
        return HENKA_ERROR_LIMIT;
    }
    result = sandbox3d_authoring_next_geometry_revision(
        object, &next_geometry_revision);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_authoring_mesh_history_create(
        candidate, object->history_steps, &candidate_history);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_evaluate_render(
            object, candidate, &candidate_render, &candidate_bounds);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_prepare_selection_repair(
            object,
            candidate,
            object->selected_face,
            allow_selection_fallback,
            &selection_plan);
    }
    had_old_collider = sandbox3d_authoring_get_physics_collider(object, &old_collider) == HENKA_SUCCESS &&
        object->physics_world != NULL && object->physics_body != HENKA_INVALID_PHYSICS_BODY_ID;
    target_scene = object->scene;
    if (result == HENKA_SUCCESS)
    {
        /* Stage the full presentation; failed loads preserve live history
         * and scene revision, including ordinary standalone source reloads. */
        result = henka_scene_clone(object->scene, &prepared_scene);
        if (result == HENKA_SUCCESS) target_scene = prepared_scene;
    }
    if (result == HENKA_SUCCESS && project_transform != NULL)
    {
        result = henka_scene_clear_entity_local_bounds(target_scene, object->entity);
        if (result == HENKA_SUCCESS) result = henka_scene_set_entity_transform(target_scene, object->entity, *project_transform);
        if (result == HENKA_SUCCESS) result = henka_scene_set_entity_visible(target_scene, object->entity, project_visible);
        if (result == HENKA_SUCCESS && project_material != NULL)
            result = henka_scene_apply_material_asset_override(target_scene, object->entity,
                project_material_asset, *project_material);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_mesh(target_scene, object->entity, candidate_render);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_local_bounds(target_scene, object->entity, candidate_bounds);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_set_physics_bounds(object, &candidate_bounds);
        physics_changed = result == HENKA_SUCCESS && had_old_collider;
    }
    if (result == HENKA_SUCCESS && prepared_scene != NULL)
    {
        result = henka_scene_replace_contents(object->scene, prepared_scene);
        scene_swapped = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        /* Resize all component stores only after the external scene/runtime
         * transaction is ready; the helper itself commits all three stores
         * together or leaves them untouched. */
        result = sandbox3d_authoring_resize_selection_for_mesh(object, candidate);
    }
    if (result != HENKA_SUCCESS)
    {
        if (scene_swapped)
        {
            /* replace_contents was a no-allocation swap, so the clone owns
             * the original state. No intermediate scene or object revision
             * is published when selection allocation fails. */
            const henka_result restored = henka_scene_replace_contents(object->scene, prepared_scene);
            if (restored != HENKA_SUCCESS)
            {
                /* Slot identities are unchanged by the synchronous transaction. */
                HENKA_LOG_ERROR("Authoring project scene rollback failed.");
                result = HENKA_ERROR_INVALID_STATE;
                candidate_render = NULL; /* retain mesh still borrowed by the live scene */
            }
        }
        if (physics_changed && henka_physics_body_set_collider(
                object->physics_world, object->physics_body, old_collider) != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR("Authoring project collider rollback failed.");
            result = HENKA_ERROR_INVALID_STATE;
        }
        henka_scene_destroy(prepared_scene);
        henka_mesh_destroy(candidate_render);
        henka_authoring_mesh_history_destroy(candidate_history);
        sandbox3d_authoring_destroy_face_selection_plan(&selection_plan);
        return result;
    }
    henka_scene_destroy(prepared_scene);
    {
        henka_authoring_mesh* old_mesh = object->mesh;
        henka_authoring_mesh_history* old_history = object->history;
        henka_mesh* old_render_mesh = object->render_mesh;
        object->mesh = candidate;
        object->history = candidate_history;
        object->render_mesh = candidate_render;
        object->geometry_revision = next_geometry_revision;
        if (selection_plan.ready)
        {
            sandbox3d_authoring_commit_face_selection_plan(object, &selection_plan);
        }
        else
        {
            sandbox3d_authoring_remove_invalid_component_selection(object);
            sandbox3d_authoring_repair_selected_face_identity(
                object, object->selected_face, allow_selection_fallback);
        }
        henka_authoring_mesh_destroy(old_mesh);
        henka_authoring_mesh_history_destroy(old_history);
        henka_mesh_destroy(old_render_mesh);
    }
    sandbox3d_authoring_reset_selection_history(object);
    return HENKA_SUCCESS;
}

size_t sandbox3d_object_authoring_collect_user_entities(
    const henka_scene* scene,
    henka_entity* out_entities,
    size_t capacity)
{
    size_t count;
    size_t index;

    if (scene == NULL)
    {
        return 0U;
    }

    count = 0U;
    for (index = 0U; index < henka_scene_get_entity_count(scene); ++index)
    {
        henka_entity entity = henka_scene_get_entity_at_index(scene, index);
        if (entity == HENKA_INVALID_ENTITY || henka_scene_is_entity_helper(scene, entity))
        {
            continue;
        }

        if (out_entities != NULL && count < capacity)
        {
            out_entities[count] = entity;
        }
        ++count;
    }

    return count;
}

bool sandbox3d_object_authoring_can_edit_entity(
    const henka_scene* scene,
    henka_entity entity)
{
    return scene != NULL &&
        entity != HENKA_INVALID_ENTITY &&
        henka_scene_is_entity_valid(scene, entity) &&
        !henka_scene_is_entity_helper(scene, entity);
}

henka_result sandbox3d_object_authoring_duplicate_entity(
    henka_scene* scene,
    henka_entity source,
    const char* duplicate_name,
    henka_entity* out_duplicate)
{
    henka_entity duplicate;
    henka_entity source_parent;
    henka_transform transform;
    henka_mesh* mesh;
    henka_material material;
    const henka_material_asset* material_asset;
    henka_bounds bounds = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    henka_interaction_desc interaction;
    uint32_t flags;
    const char* tag;
    henka_result result;
    bool has_bounds;

    if (out_duplicate == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_duplicate = HENKA_INVALID_ENTITY;

    if (!sandbox3d_object_authoring_can_edit_entity(scene, source) ||
        duplicate_name == NULL || duplicate_name[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_scene_get_entity_local_transform(scene, source, &transform) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(scene, source, &source_parent) != HENKA_SUCCESS ||
        henka_scene_get_entity_mesh(scene, source, &mesh) != HENKA_SUCCESS ||
        henka_scene_get_entity_material(scene, source, &material) != HENKA_SUCCESS ||
        henka_scene_get_entity_material_asset(scene, source, &material_asset) != HENKA_SUCCESS ||
        henka_scene_get_entity_interaction(scene, source, &interaction) != HENKA_SUCCESS ||
        henka_scene_get_entity_flags(scene, source, &flags) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    tag = henka_scene_get_entity_tag(scene, source);
    has_bounds = henka_scene_get_entity_local_bounds(scene, source, &bounds) == HENKA_SUCCESS;
    duplicate = henka_scene_create_entity_named(scene, duplicate_name);
    if (duplicate == HENKA_INVALID_ENTITY)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    result = henka_scene_set_entity_transform(scene, duplicate, transform);
    if (result == HENKA_SUCCESS && mesh != NULL)
    {
        result = henka_scene_set_entity_mesh(scene, duplicate, mesh);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_material(scene, duplicate, material);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_material_asset(scene, duplicate, material_asset);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_tag(scene, duplicate, tag);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_visible(
            scene,
            duplicate,
            henka_scene_is_entity_visible(scene, source));
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_flags(scene, duplicate, flags);
    }
    if (result == HENKA_SUCCESS)
    {
        result = has_bounds
            ? henka_scene_set_entity_local_bounds(scene, duplicate, bounds)
            : henka_scene_clear_entity_local_bounds(scene, duplicate);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_interaction(scene, duplicate, &interaction);
    }
    if (result == HENKA_SUCCESS && source_parent != HENKA_INVALID_ENTITY)
    {
        result = henka_scene_set_entity_parent(
            scene,
            duplicate,
            source_parent,
            HENKA_SCENE_PARENT_KEEP_LOCAL);
    }

    if (result != HENKA_SUCCESS)
    {
        henka_scene_destroy_entity(scene, duplicate);
        return result;
    }

    *out_duplicate = duplicate;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_object_create_from_owned_mesh(
    henka_engine* engine,
    henka_scene* scene,
    henka_entity entity,
    henka_authoring_mesh* mesh,
    size_t history_steps,
    sandbox3d_authoring_object** out_object)
{
    sandbox3d_authoring_object* object;
    henka_mesh* old_mesh = NULL;
    henka_bounds bounds = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    henka_result result;

    if (out_object == NULL || engine == NULL || scene == NULL || mesh == NULL ||
        entity == HENKA_INVALID_ENTITY || !henka_scene_is_entity_valid(scene, entity))
    {
        henka_authoring_mesh_destroy(mesh);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_has_render_revision_capacity(scene, 4U))
    {
        henka_authoring_mesh_destroy(mesh);
        return HENKA_ERROR_LIMIT;
    }
    *out_object = NULL;
    object = henka_calloc(1U, sizeof(*object));
    if (object == NULL)
    {
        henka_authoring_mesh_destroy(mesh);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    object->engine = engine;
    object->scene = scene;
    object->entity = entity;
    object->mesh = mesh;
    object->geometry_revision = 1U;
    object->history_steps = history_steps;
    /* Initial convenience slots are not a capacity limit. */
    object->animation_clips = henka_calloc(8U, sizeof(*object->animation_clips));
    if (object->animation_clips == NULL)
    {
        /* No scene publication or other owned allocation has occurred. */
        henka_authoring_mesh_destroy(mesh);
        henka_free(object);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    object->animation_slot_count = 8U;
    object->animation_slot_capacity = 8U;
    /* New authoring objects enter object-selection state. Component overlays
     * are opt-in after the user picks a vertex, edge, or face; seeding face 1
     * here hid the real logical-object silhouette immediately after import. */
    object->selected_face = HENKA_AUTHORING_INVALID_ID;
    object->preview_selected_face = HENKA_AUTHORING_INVALID_ID;
    object->merge_distance = 0.001f;
    object->bevel_width = 0.05f;
    object->selection_mode = SANDBOX3D_AUTHORING_SELECTION_FACE;
    object->active_component_id = HENKA_AUTHORING_INVALID_ID;
    object->selected_face_count = 0U;
    object->physics_body = HENKA_INVALID_PHYSICS_BODY_ID;
    result = sandbox3d_authoring_resize_selection_for_mesh(object, mesh);
    if (result != HENKA_SUCCESS)
    {
        sandbox3d_authoring_object_destroy(object);
        return result;
    }
    result=sandbox3d_authoring_reserve_selection_history(object,1U);
    if (result!=HENKA_SUCCESS)
    {
        sandbox3d_authoring_object_destroy(object);
        return result;
    }
    sandbox3d_authoring_reset_selection_history(object);
    result = henka_authoring_mesh_history_create(mesh, history_steps, &object->history);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_evaluate_render(object, mesh, &object->render_mesh, &bounds);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_get_entity_mesh(scene, entity, &old_mesh);
    }
    if (result == HENKA_SUCCESS)
    {
        object->previous_scene_mesh = old_mesh;
        object->had_previous_bounds = henka_scene_get_entity_local_bounds(
            scene, entity, &object->previous_bounds) == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_mesh(scene, entity, object->render_mesh);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_local_bounds(scene, entity, bounds);
    }
    if (result != HENKA_SUCCESS)
    {
        if (object->render_mesh != NULL)
        {
            (void)henka_scene_set_entity_mesh(scene, entity, old_mesh);
        }
        if (object->had_previous_bounds)
        {
            (void)henka_scene_set_entity_local_bounds(scene, entity, object->previous_bounds);
        }
        else
        {
            (void)henka_scene_clear_entity_local_bounds(scene, entity);
        }
        sandbox3d_authoring_object_destroy(object);
        return result;
    }
    *out_object = object;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_create_box(
    henka_engine* engine,
    henka_scene* scene,
    henka_entity entity,
    float width,
    float height,
    float depth,
    const henka_authoring_mesh_desc* mesh_desc,
    size_t history_steps,
    sandbox3d_authoring_object** out_object)
{
    henka_authoring_mesh_desc default_desc;
    henka_authoring_mesh* mesh = NULL;
    henka_result result;

    if (out_object == NULL || engine == NULL || scene == NULL ||
        entity == HENKA_INVALID_ENTITY || !henka_scene_is_entity_valid(scene, entity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_object = NULL;
    default_desc = henka_authoring_mesh_desc_default();
    result = henka_authoring_mesh_create_box(
        mesh_desc == NULL ? &default_desc : mesh_desc, width, height, depth, &mesh);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    return sandbox3d_authoring_object_create_from_owned_mesh(
        engine, scene, entity, mesh, history_steps, out_object);
}

henka_result sandbox3d_authoring_object_create_from_mesh(
    henka_engine* engine,
    henka_scene* scene,
    henka_entity entity,
    const henka_authoring_mesh* source,
    size_t history_steps,
    sandbox3d_authoring_object** out_object)
{
    henka_authoring_mesh* mesh = NULL;
    henka_result result;

    if (out_object == NULL || source == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_object = NULL;
    result = henka_authoring_mesh_clone(source, &mesh);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = sandbox3d_authoring_object_create_from_owned_mesh(
        engine, scene, entity, mesh, history_steps, out_object);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_object_create_from_model_geometry(
    henka_engine* engine,
    henka_scene* scene,
    henka_entity entity,
    const henka_model_data* primitive,
    const henka_obj_polygon_provenance* provenance,
    size_t history_steps,
    sandbox3d_authoring_object** out_object)
{
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id* vertex_ids = NULL;
    size_t* weld_hash_heads = NULL;
    size_t* weld_hash_next = NULL;
    uint32_t* polygon_indices=NULL;
    henka_authoring_vertex_id* polygon_vertices=NULL;
    size_t polygon_cursor=0U,polygon_count=provenance?provenance->polygon_count:0U;
    size_t max_face_corners=HENKA_AUTHORING_MESH_DEFAULT_MAX_FACE_CORNERS;
    size_t face_count;
    size_t vertex_index;
    size_t index_offset;
    henka_result result;

    if (out_object != NULL) *out_object = NULL;
    if (engine==NULL || scene==NULL || out_object==NULL ||
        primitive == NULL || primitive->vertices == NULL || primitive->indices == NULL ||
        primitive->vertex_count < 3U || primitive->index_count < 3U ||
        primitive->index_count % 3U != 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face_count = primitive->index_count / 3U;
    /* Ordered, disjoint known source spans only. Reserve native corner
     * capacity from proven source counts instead of imposing a fixed cap. */
    size_t previous_end=0U;
    if (polygon_count && (!provenance->polygons || polygon_count>face_count))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<polygon_count;++i)
    {
        const henka_obj_polygon_span p=provenance->polygons[i];
        if (p.first_index%3U || p.index_count<6U || p.index_count%3U ||
            p.first_index<previous_end || p.first_index>primitive->index_count ||
            p.index_count>primitive->index_count-p.first_index)
            return HENKA_ERROR_INVALID_ARGUMENT;
        previous_end=(size_t)p.first_index+p.index_count;
        const size_t corners=p.index_count/3U+2U;
        if (corners>max_face_corners) max_face_corners=corners;
        face_count-=p.index_count/3U-1U;
    }
    /* Imported draw indices are uint32. Reserve the worst-case distinct
     * topology plus optional editing headroom, not a product-wide quota. */
    const size_t maximum=UINT32_MAX-1U;
    const size_t vertices=primitive->vertex_count<maximum?primitive->vertex_count:maximum;
    const size_t edges=primitive->index_count<maximum?primitive->index_count:maximum;
    const henka_authoring_mesh_desc exact={vertices,edges,face_count,max_face_corners};
    desc=(henka_authoring_mesh_desc){
        vertices<=maximum-SANDBOX3D_AUTHORING_IMPORT_VERTEX_RESERVE?
            vertices+SANDBOX3D_AUTHORING_IMPORT_VERTEX_RESERVE:maximum,
        edges<=maximum-SANDBOX3D_AUTHORING_IMPORT_EDGE_RESERVE?
            edges+SANDBOX3D_AUTHORING_IMPORT_EDGE_RESERVE:maximum,
        face_count<=maximum-SANDBOX3D_AUTHORING_IMPORT_FACE_RESERVE?
            face_count+SANDBOX3D_AUTHORING_IMPORT_FACE_RESERVE:maximum,
        max_face_corners};
    result=henka_authoring_mesh_create(&desc,&mesh);
    if (result==HENKA_ERROR_OUT_OF_MEMORY || result==HENKA_ERROR_LIMIT)
        result=henka_authoring_mesh_create(&exact,&mesh);
    if (result!=HENKA_SUCCESS) return result;
    vertex_ids = henka_calloc(primitive->vertex_count, sizeof(*vertex_ids));
    weld_hash_heads = henka_calloc(
        SANDBOX3D_AUTHORING_IMPORT_WELD_BUCKET_COUNT,
        sizeof(*weld_hash_heads));
    weld_hash_next = henka_calloc(primitive->vertex_count, sizeof(*weld_hash_next));
    if (polygon_count)
    {
        polygon_indices=henka_calloc(max_face_corners,sizeof(*polygon_indices));
        polygon_vertices=henka_calloc(max_face_corners,sizeof(*polygon_vertices));
    }
    if (vertex_ids == NULL || weld_hash_heads == NULL || weld_hash_next == NULL ||
        (polygon_count && (!polygon_indices || !polygon_vertices)))
    {
        result=HENKA_ERROR_OUT_OF_MEMORY;
        goto import_failure;
    }
    for (vertex_index = 0U;
         vertex_index < SANDBOX3D_AUTHORING_IMPORT_WELD_BUCKET_COUNT;
         ++vertex_index)
    {
        weld_hash_heads[vertex_index] = SIZE_MAX;
    }
    for (vertex_index = 0U; vertex_index < primitive->vertex_count; ++vertex_index)
    {
        const henka_model_vertex* source = &primitive->vertices[vertex_index];
        size_t bucket;
        size_t candidate_index;
        size_t welded_index = SIZE_MAX;

        if (!sandbox3d_authoring_import_weld_bucket(source->position, &bucket))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto import_failure;
        }

        for (candidate_index = weld_hash_heads[bucket];
             candidate_index != SIZE_MAX;
             candidate_index = weld_hash_next[candidate_index])
        {
            if (sandbox3d_authoring_import_weld_positions_match(
                    source->position,
                    primitive->vertices[candidate_index].position))
            {
                welded_index = candidate_index;
                break;
            }
        }
        if (welded_index != SIZE_MAX)
        {
            vertex_ids[vertex_index] = vertex_ids[welded_index];
        }
        else
        {
            result = henka_authoring_mesh_add_vertex(
                mesh,
                source->position,
                source->uv,
                source->material_region,
                &vertex_ids[vertex_index]);
            if (result != HENKA_SUCCESS)
            {
                goto import_failure;
            }
            weld_hash_next[vertex_index] = weld_hash_heads[bucket];
            weld_hash_heads[bucket] = vertex_index;
        }
    }
    for (index_offset = 0U; index_offset < primitive->index_count;)
    {
        uint32_t triangle[3]={primitive->indices[index_offset],primitive->indices[index_offset+1U],primitive->indices[index_offset+2U]};
        henka_authoring_vertex_id triangle_ids[3];
        uint32_t* source_indices=triangle;
        henka_authoring_vertex_id* face_vertices=triangle_ids;
        size_t corner_count=3U,consumed=3U;
        henka_authoring_face_id face_id;
        if (polygon_cursor<polygon_count && provenance->polygons[polygon_cursor].first_index==index_offset)
        {
            const henka_obj_polygon_span p=provenance->polygons[polygon_cursor++];
            result=henka_obj_polygon_corner_indices(primitive,p,polygon_indices,max_face_corners,&corner_count);
            if (result!=HENKA_SUCCESS) goto import_failure;
            source_indices=polygon_indices;
            face_vertices=polygon_vertices;
            consumed=p.index_count;
        }
        for (size_t corner=0U;corner<corner_count;++corner)
        {
            if (source_indices[corner]>=primitive->vertex_count)
            {
                result=HENKA_ERROR_INVALID_ARGUMENT;
                goto import_failure;
            }
            face_vertices[corner]=vertex_ids[source_indices[corner]];
        }
        result=henka_authoring_mesh_add_face(mesh,face_vertices,corner_count,
            primitive->vertices[source_indices[0]].material_region,true,&face_id);
        if (result!=HENKA_SUCCESS) goto import_failure;
        for (size_t corner=0U;corner<corner_count;++corner)
        {
            result=henka_authoring_mesh_set_face_corner_uv(mesh,face_id,corner,
                primitive->vertices[source_indices[corner]].uv);
            if (result!=HENKA_SUCCESS) goto import_failure;
        }
        index_offset+=consumed;
    }
    henka_free(polygon_indices);
    henka_free(polygon_vertices);
    henka_free(vertex_ids);
    henka_free(weld_hash_heads);
    henka_free(weld_hash_next);
    if (!henka_authoring_mesh_validate(mesh))
    {
        henka_authoring_mesh_destroy(mesh);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result=sandbox3d_authoring_object_create_from_owned_mesh(
        engine, scene, entity, mesh, history_steps, out_object);
    if (result==HENKA_SUCCESS && provenance && provenance->triangulated_polygon_count>0U)
        HENKA_LOG_WARN("OBJ native import retained %zu source n-gon(s) as validated renderer triangles; no unsafe polygon reconstruction.",
            provenance->triangulated_polygon_count);
    return result;

import_failure:
    henka_free(polygon_indices);
    henka_free(polygon_vertices);
    henka_free(vertex_ids);
    henka_free(weld_hash_heads);
    henka_free(weld_hash_next);
    henka_authoring_mesh_destroy(mesh);
    return result;
}

henka_result sandbox3d_authoring_object_create_from_model_primitive(
    henka_engine* engine,henka_scene* scene,henka_entity entity,
    const henka_model_scene_primitive* primitive,size_t history_steps,
    sandbox3d_authoring_object** out_object)
{
    if (out_object) *out_object=NULL;
    if (!primitive) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_model_data view={0};
    view.vertices=primitive->vertices;view.indices=primitive->indices;
    view.vertex_count=primitive->vertex_count;view.index_count=primitive->index_count;
    return sandbox3d_authoring_object_create_from_model_geometry(engine,scene,entity,&view,
        NULL,history_steps,out_object);
}

henka_result sandbox3d_authoring_object_create_from_model_data(
    henka_engine* engine,henka_scene* scene,henka_entity entity,
    const henka_model_data* model,const henka_obj_polygon_provenance* provenance,
    size_t history_steps,sandbox3d_authoring_object** out_object)
{
    return sandbox3d_authoring_object_create_from_model_geometry(engine,scene,entity,model,
        provenance,history_steps,out_object);
}

henka_result sandbox3d_authoring_object_create_from_obj(
    henka_engine* engine,henka_scene* scene,henka_entity entity,const char* path,
    size_t history_steps,sandbox3d_authoring_object** out_object)
{
    if (out_object) *out_object=NULL;
    if (!engine || !scene || !path || !out_object) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_model_data model={0};
    henka_obj_polygon_provenance provenance={0};
    henka_result result=henka_model_data_load_obj_with_provenance(path,&model,&provenance);
    if (result==HENKA_SUCCESS)
        result=sandbox3d_authoring_object_create_from_model_data(engine,scene,entity,&model,&provenance,
            history_steps,out_object);
    henka_obj_polygon_provenance_destroy(&provenance);
    henka_model_data_destroy(&model);
    return result;
}

void sandbox3d_authoring_object_destroy(sandbox3d_authoring_object* object)
{
    if (object == NULL)
    {
        return;
    }
    if (object->preview_active)
    {
        (void)sandbox3d_authoring_cancel_preview_internal(object);
    }
    if (object->scene != NULL &&
        henka_scene_is_entity_valid(object->scene, object->entity))
    {
        henka_mesh* scene_mesh = NULL;
        if (henka_scene_get_entity_mesh(object->scene, object->entity, &scene_mesh) == HENKA_SUCCESS &&
            scene_mesh == object->render_mesh)
        {
            if (object->previous_scene_mesh != NULL)
            {
                (void)henka_scene_set_entity_mesh(
                    object->scene, object->entity, object->previous_scene_mesh);
            }
            else
            {
                (void)henka_scene_clear_entity_mesh(object->scene, object->entity);
            }
            if (object->had_previous_bounds)
            {
                (void)henka_scene_set_entity_local_bounds(
                    object->scene, object->entity, object->previous_bounds);
            }
            else
            {
                (void)henka_scene_clear_entity_local_bounds(object->scene, object->entity);
            }
        }
    }
    for (size_t i=0U;i<object->animation_slot_count;++i)
        henka_skeletal_clip_destroy(object->animation_clips[i]);
    henka_free(object->animation_clips);
    henka_skin_binding_destroy(object->skin_binding);
    henka_skeleton_pose_destroy(&object->skin_preview_pose);
    henka_skeleton_pose_destroy(&object->skin_sample_scratch);
    henka_skeleton_destroy(&object->rig);
    henka_mesh_destroy(object->render_mesh);
    henka_authoring_mesh_history_destroy(object->history);
    henka_authoring_mesh_destroy(object->mesh);
    sandbox3d_authoring_selection_destroy(
        &object->selected_vertex_bits, &object->selected_vertices);
    sandbox3d_authoring_selection_destroy(
        &object->selected_edge_bits, &object->selected_edges);
    sandbox3d_authoring_selection_destroy(
        &object->selected_face_bits, &object->selected_faces);
    sandbox3d_authoring_clear_component_selection_history(object);
    henka_free(object->component_selection_history);
    henka_free(object->selection_history);
    sandbox3d_paint_destroy(&object->paint);
    henka_settings_destroy(object->scene_saved_metadata);
    henka_free(object->source_path);
    henka_free(object);
}

henka_result sandbox3d_authoring_object_bind_physics(
    sandbox3d_authoring_object* object,
    henka_physics_world* world,
    henka_physics_body_id body)
{
    henka_physics_body_state body_state;
    henka_bounds bounds;

    if (object == NULL || world == NULL || body == HENKA_INVALID_PHYSICS_BODY_ID ||
        henka_scene_get_entity_local_bounds(object->scene, object->entity, &bounds) != HENKA_SUCCESS ||
        henka_physics_body_get_state(world, body, &body_state) != HENKA_SUCCESS ||
        body_state.collider.shape != HENKA_PHYSICS_SHAPE_BOX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    body_state.collider.offset = bounds.center;
    body_state.collider.data.box.half_extents = henka_physics_editor_box_extents(bounds);
    if (henka_physics_body_set_collider(world, body, body_state.collider) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    object->physics_world = world;
    object->physics_body = body;
    return HENKA_SUCCESS;
}

void sandbox3d_authoring_object_unbind_physics(sandbox3d_authoring_object* object)
{
    if (object != NULL)
    {
        object->physics_world = NULL;
        object->physics_body = HENKA_INVALID_PHYSICS_BODY_ID;
    }
}

const henka_mesh* sandbox3d_authoring_object_get_previous_scene_mesh(const sandbox3d_authoring_object* object)
{
    return object?object->previous_scene_mesh:NULL;
}

bool sandbox3d_authoring_object_can_retarget_scene(
    const sandbox3d_authoring_object* object,const henka_scene* destination)
{
    henka_mesh* mesh=NULL;
    return object && destination && !object->preview_active &&
        henka_scene_get_entity_mesh(destination,object->entity,&mesh)==HENKA_SUCCESS &&
        mesh==object->render_mesh;
}

void sandbox3d_authoring_object_retarget_scene_prevalidated(
    sandbox3d_authoring_object* object,henka_scene* destination)
{
    if (object) object->scene=destination;
}

henka_result sandbox3d_authoring_object_prepare_existing_box_binding(
    sandbox3d_authoring_object* object,henka_physics_world* world,
    henka_physics_body_id body,const henka_scene* linked_scene)
{
    henka_physics_body_state state;
    if (!object || !world || !linked_scene || object->physics_world ||
        henka_physics_body_get_state(world,body,&state)!=HENKA_SUCCESS ||
        state.linked_scene!=linked_scene || state.linked_entity!=object->entity ||
        state.type!=HENKA_PHYSICS_BODY_STATIC || state.collider.shape!=HENKA_PHYSICS_SHAPE_BOX)
        return HENKA_ERROR_INVALID_STATE;
    object->physics_world=world;object->physics_body=body;
    return HENKA_SUCCESS;
}

henka_entity sandbox3d_authoring_object_get_entity(const sandbox3d_authoring_object* object)
{
    return object == NULL ? HENKA_INVALID_ENTITY : object->entity;
}

uint64_t sandbox3d_authoring_object_get_geometry_revision(
    const sandbox3d_authoring_object* object)
{
    return object == NULL ? 0U : object->geometry_revision;
}

henka_result sandbox3d_authoring_object_get_scene_geometry(
    const sandbox3d_authoring_object* object,
    const henka_scene_document_object* document_object,
    const henka_authoring_mesh** out_mesh)
{
    if (!out_mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_mesh=NULL;
    if (!object || !document_object || !object->mesh || !document_object->id)
        return HENKA_ERROR_INVALID_ARGUMENT;
    /* A scene geometry checkpoint cannot claim to persist these separate
     * authoring owners. Never replace them with a baked/flattened substitute. */
    if (object->preview_active || object->preview_is_skin || object->modifier_recipe.count ||
        object->paint.extra || object->paint.base_hidden || object->rig.count || object->skin_binding)
        return HENKA_ERROR_INVALID_STATE;
    for (size_t y=0;y<SANDBOX3D_TILE;++y)
        for (size_t x=0;x<SANDBOX3D_TILE;++x)
            if (object->paint.image.pixel[y][x]) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<object->animation_slot_count;++i)
        if (object->animation_clips[i]) return HENKA_ERROR_INVALID_STATE;
    if (document_object->source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH &&
        document_object->id==object->scene_saved_geometry_id &&
        object->geometry_revision==object->scene_saved_geometry_revision &&
        strcmp(document_object->source.path,object->scene_saved_geometry_path)==0)
        return HENKA_SUCCESS;
    *out_mesh=object->mesh;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_checkpoint_animation_state(
    const sandbox3d_authoring_object* object,bool* store_slots)
{
    if (object->preview_active || object->preview_is_skin ||
        (object->skin_binding && (!sandbox3d_authoring_object_skin_binding_is_current(object) ||
            henka_skin_binding_weight_edit_active(object->skin_binding))))
        return HENKA_ERROR_INVALID_STATE;
    if (object->animation_player.playing || object->animation_player.incoming)
        return HENKA_ERROR_INVALID_STATE;
    if(object->startup_clip_enabled && (!object->skin_binding ||
        object->startup_clip_slot>=object->animation_slot_count ||
        !object->animation_clips[object->startup_clip_slot] ||
        object->startup_clip_mode<HENKA_SKELETAL_CLAMP ||
        object->startup_clip_mode>HENKA_SKELETAL_PING_PONG))
        return HENKA_ERROR_INVALID_STATE;
    *store_slots=object->startup_clip_enabled || object->animation_slot_count!=8U || object->animation_slot!=0U;
    for (size_t i=0;i<object->animation_slot_count;++i)
    {
        if (!object->animation_clips[i]) continue;
        if (!henka_skeletal_rigs_match(&object->rig,henka_skeletal_clip_get_skeleton(object->animation_clips[i])))
            return HENKA_ERROR_INVALID_STATE;
        *store_slots=true;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_get_scene_source_snapshot(
    const sandbox3d_authoring_object* object,const henka_scene_document_object* document_object,
    bool force,const henka_authoring_mesh** out_mesh,henka_settings** out_metadata)
{
    if (!out_mesh || !out_metadata || *out_metadata) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_mesh=NULL;
    if (!object || !object->mesh || !document_object || !document_object->id)
        return HENKA_ERROR_INVALID_ARGUMENT;
    bool store_slots=false;
    henka_result admission=sandbox3d_checkpoint_animation_state(object,&store_slots);
    if (admission!=HENKA_SUCCESS) return admission;
    sandbox3d_tile applied_tile={0};
    bool applied=false;
    henka_settings* definition=NULL;
    char definition_identity[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_result material_result=sandbox3d_capture_scene_material(object->engine,object->scene,object->entity,&applied,&applied_tile,
        &definition,definition_identity,sizeof(definition_identity));
    if (material_result!=HENKA_SUCCESS) return material_result;
    bool rich=store_slots || object->rig.count || definition || applied || object->modifier_recipe.count || object->paint.extra || object->paint.base_hidden ||
        document_object->source.native_metadata_path[0];
    for (size_t y=0;!rich && y<SANDBOX3D_TILE;++y)
        for (size_t x=0;x<SANDBOX3D_TILE;++x)
            if (object->paint.image.pixel[y][x]) {rich=true;break;}
    henka_settings* metadata=NULL;
    if (rich)
    {
        henka_result r=sandbox3d_scene_metadata_encode_rig(&object->modifier_recipe,&object->paint,applied?&applied_tile:NULL,
            definition,definition?definition_identity:NULL,&object->rig,&metadata);
        henka_settings_destroy(definition);
        if (r==HENKA_SUCCESS) r=sandbox3d_scene_metadata_attach_binding(metadata,object->skin_binding);
        if (r==HENKA_SUCCESS && store_slots) r=sandbox3d_scene_metadata_attach_clips(
            metadata,object->animation_clips,object->animation_slot_count,object->animation_slot);
        if(r==HENKA_SUCCESS && object->startup_clip_enabled)r=sandbox3d_scene_metadata_attach_startup_clip(
            metadata,object->animation_clips,object->animation_slot_count,object->startup_clip_slot,object->startup_clip_mode);
        if (r==HENKA_SUCCESS && object->gait.fade_ms)
        {
            sandbox3d_gait_profile gait=object->gait;
            r=sandbox3d_gait_metadata(metadata,NULL,&gait,object->animation_clips,object->animation_slot_count,
                object->startup_clip_slot,object->startup_clip_mode);
        }
        if (r!=HENKA_SUCCESS) {henka_settings_destroy(metadata);return r;}
    }
    if (!force && document_object->source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH &&
        document_object->id==object->scene_saved_geometry_id &&
        object->geometry_revision==object->scene_saved_geometry_revision &&
        !strcmp(document_object->source.path,object->scene_saved_geometry_path) &&
        !strcmp(document_object->source.native_metadata_path,object->scene_saved_metadata_path) &&
        henka_settings_equal(metadata,object->scene_saved_metadata))
    {
        henka_settings_destroy(metadata);
        return HENKA_SUCCESS;
    }
    *out_metadata=metadata;
    *out_mesh=object->mesh;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_scene_checkpoint_matches(
    const sandbox3d_authoring_object* object,const char* root,
    const henka_scene_document_object* document_object,bool* out_matches)
{
    if (!object || !root || !document_object || !out_matches) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_matches=false;
    if (document_object->source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        document_object->id!=object->scene_saved_geometry_id ||
        object->geometry_revision!=object->scene_saved_geometry_revision ||
        strcmp(document_object->source.path,object->scene_saved_geometry_path) ||
        strcmp(document_object->source.native_metadata_path,object->scene_saved_metadata_path)) return HENKA_SUCCESS;
    char *mesh_path=NULL,*metadata_path=NULL;
    bool exists=false,regular=false;
    henka_result r=sandbox3d_project_path_validate_no_reparse_ancestors(root,document_object->source.path);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(root,document_object->source.path,&mesh_path);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_get_file_state(mesh_path,&exists,&regular);
    bool matches=false;
    if (r==HENKA_SUCCESS && exists && regular) r=henka_authoring_mesh_matches_file(object->mesh,mesh_path,&matches);
    /* A changed or missing mesh cannot be reused. Metadata need not be
     * parsed in that case because both sources will be newly staged. */
    if (r==HENKA_SUCCESS && matches && document_object->source.native_metadata_path[0])
    {
        r=sandbox3d_project_path_validate_no_reparse_ancestors(root,document_object->source.native_metadata_path);
        if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(root,document_object->source.native_metadata_path,&metadata_path);
        if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_distinct_destinations(mesh_path,metadata_path);
        exists=false;regular=false;
        if (r==HENKA_SUCCESS) r=sandbox3d_project_path_get_file_state(metadata_path,&exists,&regular);
        matches=false;
        if (r==HENKA_SUCCESS && exists && regular)
        {
            henka_settings* disk=NULL;
            r=henka_settings_create(&disk);
            if (r==HENKA_SUCCESS) r=henka_settings_load_file_unique(disk,metadata_path);
            if (r==HENKA_SUCCESS) matches=henka_settings_equal(disk,object->scene_saved_metadata);
            else if (r==HENKA_ERROR_ASSET_SOURCE) r=HENKA_SUCCESS;
            henka_settings_destroy(disk);
        }
    }
    if (r==HENKA_SUCCESS) *out_matches=matches;
    henka_free(mesh_path);henka_free(metadata_path);
    return r;
}

void sandbox3d_authoring_object_mark_scene_geometry_saved(
    sandbox3d_authoring_object* object,
    const henka_scene_document_object* document_object)
{
    if (!object || !document_object || !document_object->id ||
        document_object->source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        !document_object->source.path[0]) return;
    object->scene_saved_geometry_id=document_object->id;
    object->scene_saved_geometry_revision=object->geometry_revision;
    memcpy(object->scene_saved_geometry_path,document_object->source.path,
        sizeof(object->scene_saved_geometry_path));
}

void sandbox3d_authoring_object_mark_scene_source_saved(
    sandbox3d_authoring_object* object,const henka_scene_document_object* document_object,
    henka_settings** owned_metadata)
{
    if (!object || !document_object || !owned_metadata || !document_object->id ||
        document_object->source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        !document_object->source.path[0] ||
        (!!document_object->source.native_metadata_path[0] != !!*owned_metadata)) return;
    sandbox3d_authoring_object_mark_scene_geometry_saved(object,document_object);
    memcpy(object->scene_saved_metadata_path,document_object->source.native_metadata_path,
        sizeof(object->scene_saved_metadata_path));
    henka_settings_destroy(object->scene_saved_metadata);
    object->scene_saved_metadata=*owned_metadata;
    *owned_metadata=NULL;
    object->scene_saved_material_triangle_candidate=false;
    if (object->scene_saved_metadata &&
        henka_settings_get_int(object->scene_saved_metadata,"native_scene.version",0)==3 &&
        !henka_settings_get_bool(object->scene_saved_metadata,"native_scene.layered",true) &&
        !henka_settings_get_bool(object->scene_saved_metadata,"native_scene.applied",true))
    {
        sandbox3d_native_scene_metadata decoded={0};
        henka_result r=sandbox3d_scene_metadata_decode_mesh(
            object->scene_saved_metadata,object->mesh,&decoded);
        if (r==HENKA_SUCCESS)
            r=sandbox3d_scene_metadata_validate_renderer(&decoded,&document_object->renderer);
        if (r==HENKA_SUCCESS)
            r=sandbox3d_scene_metadata_validate_static_triangle(object->scene_saved_metadata,&decoded);
        object->scene_saved_material_triangle_candidate=r==HENKA_SUCCESS;
        sandbox3d_scene_metadata_destroy(&decoded);
    }
}

/* An inexpensive UI hint from the validated saved checkpoint, not authority
 * to publish physics. The bridge independently revalidates the current disk
 * sidecar. Unsupported metadata must never trap the ordinary shape cycle. */
bool sandbox3d_authoring_object_saved_material_triangle_candidate(
    const sandbox3d_authoring_object* object,const henka_scene_document_object* document_object)
{
    if (!object || !document_object || !object->scene_saved_material_triangle_candidate ||
        !object->scene_saved_metadata || object->preview_active ||
        object->scene_saved_geometry_id!=document_object->id ||
        object->geometry_revision!=object->scene_saved_geometry_revision ||
        strcmp(object->scene_saved_geometry_path,document_object->source.path) ||
        strcmp(object->scene_saved_metadata_path,document_object->source.native_metadata_path) ||
        object->modifier_recipe.count || object->rig.count || object->skin_binding ||
        object->paint.extra || object->paint.base_hidden || object->startup_clip_enabled)
        return false;
    const char* identity=henka_settings_get_string(object->scene_saved_metadata,
        "native_scene.definition_identity",NULL);
    return identity && !strcmp(identity,document_object->renderer.material_path);
}

/* All fallible work, including validation of the skin and every clip,
 * precedes publication. The player borrows clip storage, so detach it first. */
static void sandbox3d_take_editable_metadata(sandbox3d_authoring_object* object,
    sandbox3d_native_scene_metadata* decoded)
{
    object->animation_player=(henka_skeletal_player){0};
    object->animation_fraction_ms=0;
    for (size_t i=0;i<object->animation_slot_count;++i)
    {
        henka_skeletal_clip_destroy(object->animation_clips[i]);
        object->animation_clips[i]=NULL;
    }
    if (decoded->clips)
    {
        henka_free(object->animation_clips);
        object->animation_clips=decoded->clips;
        object->animation_slot_count=decoded->slots;
        object->animation_slot_capacity=decoded->slots;
        decoded->clips=NULL;
        decoded->slots=0;
    }
    object->animation_slot=decoded->active_slot;
    object->gait=decoded->gait;
    object->startup_clip_enabled=decoded->startup_clip_enabled;
    object->startup_clip_slot=decoded->startup_clip_slot;
    object->startup_clip_mode=decoded->startup_clip_mode;
    henka_skin_binding_destroy(object->skin_binding);
    object->skin_binding=decoded->binding;
    object->skin_bind_revision=decoded->binding?object->geometry_revision:0;
    decoded->binding=NULL;
    henka_skeleton_destroy(&object->rig);
    object->rig=decoded->rig;
    decoded->rig=(henka_skeleton){0};
    object->modifier_recipe=decoded->recipe;
    sandbox3d_paint_destroy(&object->paint);
    object->paint=decoded->paint;
    decoded->paint=(sandbox3d_paint){0};
}

henka_result sandbox3d_authoring_object_restore_verified_assembly_geometry(
    henka_engine* engine,henka_scene* scene,henka_entity entity,
    const char* project_root,const henka_authoring_mesh* verified_mesh,
    size_t history_steps,sandbox3d_authoring_object** out_object)
{
    if (!engine || !scene || !project_root || !verified_mesh || !out_object || *out_object)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh* clone=NULL;
    henka_result r=henka_authoring_mesh_clone(verified_mesh,&clone);
    if (r==HENKA_SUCCESS) r=sandbox3d_prepare_native_slot_materials(engine,project_root,clone);
    if (r==HENKA_SUCCESS)
        return sandbox3d_authoring_object_create_from_owned_mesh(engine,scene,entity,clone,history_steps,out_object);
    henka_authoring_mesh_destroy(clone);
    return r;
}

henka_result sandbox3d_authoring_object_restore_scene_geometry(
    henka_engine* engine,henka_scene* scene,henka_entity entity,
    const char* project_root,const henka_scene_document_object* document_object,
    size_t history_steps,sandbox3d_authoring_object** out_object)
{
    if (!out_object || *out_object || !engine || !scene || !project_root ||
        !document_object || !document_object->id ||
        document_object->source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH)
        return HENKA_ERROR_INVALID_ARGUMENT;
    char* path=NULL;
    henka_authoring_mesh* source=NULL;
    henka_result r=sandbox3d_project_path_validate_no_reparse_ancestors(project_root,document_object->source.path);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(project_root,document_object->source.path,&path);
    if (r==HENKA_SUCCESS)
    {
        bool exists=false,regular=false;
        r=sandbox3d_project_path_get_file_state(path,&exists,&regular);
        if (r==HENKA_SUCCESS && (!exists || !regular)) r=HENKA_ERROR_ASSET_SOURCE;
    }
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_load_file_new(path,&source);
    henka_settings* metadata=NULL;
    sandbox3d_native_scene_metadata decoded={0};
    if (r==HENKA_SUCCESS && document_object->source.native_metadata_path[0])
        r=sandbox3d_scene_metadata_load_mesh(source,project_root,document_object,&metadata,&decoded);
    henka_free(path);
    if (r==HENKA_SUCCESS) r=sandbox3d_prepare_native_slot_materials(engine,project_root,source);
    if (r==HENKA_SUCCESS)
    {
        r=sandbox3d_authoring_object_create_from_owned_mesh(engine,scene,entity,source,history_steps,out_object);
        source=NULL; /* create consumes mesh on every path */
        if (r==HENKA_SUCCESS)
        {
            sandbox3d_take_editable_metadata(*out_object,&decoded);
            sandbox3d_authoring_object_mark_scene_source_saved(*out_object,document_object,&metadata);
        }
    }
    henka_authoring_mesh_destroy(source);
    sandbox3d_scene_metadata_destroy(&decoded);
    henka_settings_destroy(metadata);
    return r;
}



#if defined(HENKA_SANDBOX3D_TEST_SEAM)
henka_result sandbox3d_authoring_object_force_geometry_revision_for_testing(
    sandbox3d_authoring_object* object,
    uint64_t revision)
{
    if (object == NULL || revision == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    object->geometry_revision = revision;
    return HENKA_SUCCESS;
}
#endif

const henka_authoring_mesh* sandbox3d_authoring_object_get_mesh(const sandbox3d_authoring_object* object)
{
    return object == NULL ? NULL : object->mesh;
}

const henka_authoring_mesh* sandbox3d_authoring_object_get_display_mesh(const sandbox3d_authoring_object* object)
{
    return object ? (object->preview_active ? object->preview_mesh : object->mesh) : NULL;
}

static henka_result sandbox3d_authoring_preview_modifier_stack(
    sandbox3d_authoring_object* object,const henka_authoring_modifier* modifiers,
    size_t count,bool refresh,henka_authoring_modifier_report* out_report)
{
    if (out_report) *out_report=(henka_authoring_modifier_report){0};
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (refresh ? (!object->preview_active || !object->preview_is_modifier) :
        (object->preview_active || !count)) return HENKA_ERROR_INVALID_STATE;
    if (count>HENKA_AUTHORING_MAX_MODIFIERS || (count && !modifiers))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_modifier_recipe recipe={0};
    recipe.count=count;
    for (size_t k=0U;k<count;++k) recipe.items[k]=modifiers[k];
    if (!henka_authoring_modifier_recipe_validate(&recipe))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh* candidate=NULL;
    henka_authoring_modifier_report report;
    henka_result r=henka_authoring_modifier_stack_evaluate(object->mesh,
        recipe.items,recipe.count,&candidate,&report);
    if (r!=HENKA_SUCCESS) return r;
    r=sandbox3d_authoring_object_preview_candidate(object,candidate);
    if (r!=HENKA_SUCCESS) henka_authoring_mesh_destroy(candidate);
    else
    {
        object->preview_is_modifier=true;
        object->preview_modifier_recipe=recipe;
        if (out_report) *out_report=report;
    }
    return r;
}

bool sandbox3d_authoring_object_has_region_preview(const sandbox3d_authoring_object* object)
{
    return object && object->preview_active && object->preview_is_region;
}

henka_result sandbox3d_authoring_object_preview_retopology_region(
    sandbox3d_authoring_object* object,const henka_authoring_modifier* operation,size_t* out_flips)
{
    if (out_flips) *out_flips=0;
    if (!object || !operation) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->preview_active || object->selection_mode!=SANDBOX3D_AUTHORING_SELECTION_FACE ||
        object->selected_face_count<2) return HENKA_ERROR_INVALID_STATE;
    henka_authoring_mesh* candidate=NULL;
    size_t flips=0;
    henka_result r=henka_authoring_retopology_region_evaluate(object->mesh,operation,
        object->selected_faces,object->selected_face_count,&candidate,&flips);
    if (r!=HENKA_SUCCESS) return r;
    /* A valid region may have no improving pair. Do not create history
     * or stale a skin binding for an unchanged mesh. */
    if (!flips)
    {
        henka_authoring_mesh_destroy(candidate);
        return HENKA_SUCCESS;
    }
    r=sandbox3d_authoring_object_preview_candidate(object,candidate);
    if (r!=HENKA_SUCCESS) henka_authoring_mesh_destroy(candidate);
    else
    {
        object->preview_is_region=true;
        if (out_flips) *out_flips=flips;
    }
    return r;
}

henka_result sandbox3d_authoring_object_preview_modifiers(
    sandbox3d_authoring_object* object,const henka_authoring_modifier* modifiers,
    size_t count,henka_authoring_modifier_report* out_report)
{
    return sandbox3d_authoring_preview_modifier_stack(object,modifiers,count,false,out_report);
}

henka_result sandbox3d_authoring_object_refresh_modifier_preview(
    sandbox3d_authoring_object* object,const henka_authoring_modifier* modifiers,
    size_t count,henka_authoring_modifier_report* out_report)
{
    return sandbox3d_authoring_preview_modifier_stack(object,modifiers,count,true,out_report);
}

henka_result sandbox3d_authoring_object_get_preview_modifier_recipe(
    const sandbox3d_authoring_object* object,henka_authoring_modifier_recipe* out_recipe)
{
    if (!object || !out_recipe) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!object->preview_active || !object->preview_is_modifier) return HENKA_ERROR_INVALID_STATE;
    *out_recipe=object->preview_modifier_recipe;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_set_modifier_recipe(
    sandbox3d_authoring_object* object,const henka_authoring_modifier_recipe* recipe)
{
    if (!object || !henka_authoring_modifier_recipe_validate(recipe))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->preview_active) return HENKA_ERROR_INVALID_STATE;
    object->modifier_recipe=*recipe;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_get_modifier_recipe(
    const sandbox3d_authoring_object* object,henka_authoring_modifier_recipe* out_recipe)
{
    if (!object || !out_recipe) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_recipe=object->modifier_recipe;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_preview_sculpt_from(
    const henka_authoring_mesh* source,
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* dabs,
    size_t dab_count, uint32_t symmetry_axes, henka_authoring_sculpt_report* out_report)
{
    henka_authoring_sculpt_report report={0};
    if (out_report) *out_report=report;
    if (!object || !object->mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh* candidate=NULL;
    henka_result result=henka_authoring_mesh_clone(source,&candidate);
    if (result==HENKA_SUCCESS)
        result=henka_authoring_mesh_sculpt_stroke_with_symmetry(candidate,dabs,dab_count,symmetry_axes,&report);
    if (result==HENKA_SUCCESS && report.changed_vertices)
    {
        result=sandbox3d_authoring_object_preview_candidate(object,candidate);
        if (result==HENKA_SUCCESS)
        {
            object->preview_is_sculpt=true;
            object->preview_sculpt_symmetry_axes=symmetry_axes;
            candidate=NULL;
        }
    }
    henka_authoring_mesh_destroy(candidate);
    if (result==HENKA_SUCCESS && out_report) *out_report=report;
    return result;
}

henka_result sandbox3d_authoring_object_preview_sculpt(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* dabs,
    size_t dab_count, henka_authoring_sculpt_report* out_report)
{
    return sandbox3d_authoring_object_preview_sculpt_with_symmetry(object,dabs,dab_count,0U,out_report);
}

henka_result sandbox3d_authoring_object_preview_sculpt_with_symmetry(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* dabs,
    size_t dab_count, uint32_t symmetry_axes, henka_authoring_sculpt_report* out_report)
{
    henka_authoring_sculpt_report report={0};
    if (out_report) *out_report=report;
    if (!object || !object->mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->preview_active) return HENKA_ERROR_INVALID_STATE;
    return sandbox3d_preview_sculpt_from(object->mesh,object,dabs,dab_count,symmetry_axes,out_report);
}

henka_result sandbox3d_authoring_object_extend_sculpt(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* dab,
    henka_authoring_sculpt_report* out_report)
{
    if (out_report) *out_report = (henka_authoring_sculpt_report){0};
    if (!object || !dab) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_authoring_object_has_sculpt_preview(object)) return HENKA_ERROR_INVALID_STATE;
    return sandbox3d_preview_sculpt_from(object->preview_mesh,object,dab,1U,object->preview_sculpt_symmetry_axes,out_report);
}

henka_result sandbox3d_authoring_object_preview_selected_sculpt(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* brush,
    henka_authoring_sculpt_report* out_report)
{
    return sandbox3d_authoring_object_preview_selected_sculpt_with_symmetry(object,brush,0U,out_report);
}

typedef struct sandbox3d_sculpt_selected_orbit
{
    henka_vec3 key;
    size_t order;
} sandbox3d_sculpt_selected_orbit;

static int sandbox3d_sculpt_compare_orbit(const void* left,const void* right)
{
    const sandbox3d_sculpt_selected_orbit* a=left;
    const sandbox3d_sculpt_selected_orbit* b=right;
    if (a->key.x!=b->key.x) return a->key.x<b->key.x?-1:1;
    if (a->key.y!=b->key.y) return a->key.y<b->key.y?-1:1;
    if (a->key.z!=b->key.z) return a->key.z<b->key.z?-1:1;
    return a->order==b->order?0:(a->order<b->order?-1:1);
}

static int sandbox3d_sculpt_compare_order(const void* left,const void* right)
{
    const size_t a=((const sandbox3d_sculpt_selected_orbit*)left)->order;
    const size_t b=((const sandbox3d_sculpt_selected_orbit*)right)->order;
    return a==b?0:(a<b?-1:1);
}

static bool sandbox3d_sculpt_same_orbit(henka_vec3 a,henka_vec3 b)
{
    return a.x==b.x && a.y==b.y && a.z==b.z;
}

henka_result sandbox3d_authoring_object_preview_selected_sculpt_with_symmetry(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* brush,
    uint32_t symmetry_axes, henka_authoring_sculpt_report* out_report)
{
    if (out_report) *out_report=(henka_authoring_sculpt_report){0};
    if (!object || !brush || !object->mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->preview_active || sandbox3d_authoring_object_get_selection_mode(object)!=
        SANDBOX3D_AUTHORING_SELECTION_VERTEX) return HENKA_ERROR_INVALID_STATE;
    const size_t count=sandbox3d_authoring_object_get_selected_component_count(object);
    if (!count) return HENKA_ERROR_INVALID_STATE;
    if (symmetry_axes & ~(HENKA_AUTHORING_SCULPT_SYMMETRY_X |
            HENKA_AUTHORING_SCULPT_SYMMETRY_Y | HENKA_AUTHORING_SCULPT_SYMMETRY_Z))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t allowance=henka_authoring_mesh_sculpt_capacity_with_symmetry(object->mesh,symmetry_axes);
    if (!allowance || (!symmetry_axes && count>allowance)) return HENKA_ERROR_LIMIT;
    henka_authoring_sculpt_dab* dabs=henka_calloc(count,sizeof(*dabs));
    sandbox3d_sculpt_selected_orbit* orbits=symmetry_axes && count>1U?
        henka_calloc(count,sizeof(*orbits)):NULL;
    if (!dabs || (symmetry_axes && count>1U && !orbits))
    {
        henka_free(dabs);
        henka_free(orbits);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    henka_result result=HENKA_SUCCESS;
    for (size_t i = 0; i < count; ++i)
    {
        uint32_t id;
        result = sandbox3d_authoring_object_get_selected_component_at(object, i, &id);
        if (result != HENKA_SUCCESS) break;
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(object->mesh, id);
        if (!vertex)
        {
            result = HENKA_ERROR_INVALID_STATE;
            break;
        }
        dabs[i] = *brush;
        dabs[i].center = vertex->position;
        if (orbits)
        {
            henka_vec3 key=vertex->position;
            if (symmetry_axes&HENKA_AUTHORING_SCULPT_SYMMETRY_X) key.x=fabsf(key.x);
            if (symmetry_axes&HENKA_AUTHORING_SCULPT_SYMMETRY_Y) key.y=fabsf(key.y);
            if (symmetry_axes&HENKA_AUTHORING_SCULPT_SYMMETRY_Z) key.z=fabsf(key.z);
            orbits[i]=(sandbox3d_sculpt_selected_orbit){key,i};
        }
    }
    size_t effective=count;
    if (result==HENKA_SUCCESS && orbits)
    {
        /* Selected mirror partners describe one exact spatial brush orbit,
         * not two identical brush actions. Preserve the first selected
         * member and original selection order without a tolerance merge. */
        qsort(orbits,count,sizeof(*orbits),sandbox3d_sculpt_compare_orbit);
        effective=0U;
        for (size_t i=0U;i<count;++i)
            if (effective==0U || !sandbox3d_sculpt_same_orbit(orbits[effective-1U].key,orbits[i].key))
                orbits[effective++]=orbits[i];
        qsort(orbits,effective,sizeof(*orbits),sandbox3d_sculpt_compare_order);
        for (size_t i=0U;i<effective;++i) dabs[i]=dabs[orbits[i].order];
    }
    if (result==HENKA_SUCCESS && effective>allowance) result=HENKA_ERROR_LIMIT;
    if (result==HENKA_SUCCESS)
        result=sandbox3d_authoring_object_preview_sculpt_with_symmetry(object,dabs,effective,symmetry_axes,out_report);
    henka_free(orbits);
    henka_free(dabs);
    return result;
}

static henka_result sculpt_preset_path(const char* root,const char* name,bool writing,char** path)
{
    if (!root || !*root || !name || !*name || strpbrk(name,"/\\"))
        return HENKA_ERROR_INVALID_ARGUMENT;
    char relative[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    const int written=snprintf(relative,sizeof(relative),"%s.hmrp",name);
    if (written<0 || (size_t)written>=sizeof(relative)) return HENKA_ERROR_LIMIT;
    return henka_path_resolve_confined_file(root,relative,writing,path);
}

henka_result sandbox3d_authoring_object_preview_sculpt_preset(
    sandbox3d_authoring_object* object,const char* root,const char* name)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (sandbox3d_authoring_object_has_preview(object)) return HENKA_ERROR_INVALID_STATE;
    char* path=NULL;
    henka_result result=sculpt_preset_path(root,name,false,&path);
    henka_authoring_morph_set* set=NULL;
    henka_authoring_morph_selection* weights=NULL;
    size_t count=0U;
    henka_authoring_mesh* candidate=NULL;
    if (result==HENKA_SUCCESS)
        result=henka_authoring_morph_preset_load(path,&set,&weights,&count);
    if (result==HENKA_SUCCESS)
        result=henka_authoring_morph_set_evaluate_on(set,object->mesh,weights,count,&candidate);
    if (result==HENKA_SUCCESS)
    {
        result=sandbox3d_authoring_object_preview_candidate(object,candidate);
        if (result==HENKA_SUCCESS)
        {
            object->preview_is_sculpt=true;
            candidate=NULL;
        }
    }
    henka_authoring_mesh_destroy(candidate);
    henka_authoring_morph_set_destroy(set);
    henka_free(weights);
    henka_free(path);
    return result;
}

henka_result sandbox3d_authoring_object_save_sculpt_preset(
    const sandbox3d_authoring_object* object,const char* root,const char* name)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_authoring_object_has_sculpt_preview(object)) return HENKA_ERROR_INVALID_STATE;
    char* path=NULL;
    henka_result result=sculpt_preset_path(root,name,true,&path);
    henka_authoring_morph_set* set=NULL;
    if (result==HENKA_SUCCESS)
        result=henka_authoring_morph_set_create(sandbox3d_authoring_object_get_mesh(object),&set);
    if (result==HENKA_SUCCESS)
        result=henka_authoring_morph_set_capture(set,1U,name,sandbox3d_authoring_object_get_display_mesh(object));
    const henka_authoring_morph_selection weight={1U,1.0f};
    if (result==HENKA_SUCCESS)
        result=henka_authoring_morph_preset_save_new(set,&weight,1U,path);
    henka_authoring_morph_set_destroy(set);
    henka_free(path);
    return result;
}

bool sandbox3d_authoring_object_has_sculpt_preview(const sandbox3d_authoring_object* object)
{
    return object && object->preview_active && object->preview_is_sculpt;
}

bool sandbox3d_authoring_object_has_modifier_preview(const sandbox3d_authoring_object* object)
{
    return object && object->preview_active && object->preview_is_modifier;
}

bool sandbox3d_authoring_object_has_preview(
    const sandbox3d_authoring_object* object)
{
    return object != NULL && object->preview_active;
}

static henka_result sandbox3d_authoring_preview_candidate_internal(
    sandbox3d_authoring_object* object,
    henka_authoring_mesh* candidate,bool skin_refresh)
{
    henka_mesh* candidate_render = NULL;
    henka_bounds candidate_bounds = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    henka_bounds visible_bounds = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    henka_physics_collider_desc visible_collider = {0};
    henka_mesh* visible_render = NULL;
    bool had_bounds;
    bool had_collider;
    henka_result result;

    if (object == NULL || candidate == NULL || candidate == object->mesh ||
        candidate == object->preview_mesh ||
        !henka_scene_is_entity_valid(object->scene, object->entity) ||
        !henka_authoring_mesh_validate(candidate))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if ((object->preview_is_skin && !skin_refresh) || sandbox3d_authoring_object_has_weight_edit(object))
        return HENKA_ERROR_INVALID_STATE;
    const bool replacing=object->preview_active;
    /* Preflight the forward and rollback pairs, retaining the existing
     * replacement budget. Do not cancel a valid preview before evaluation. */
    if (!henka_scene_has_render_revision_capacity(
            object->scene, replacing ? 6U : 4U))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (henka_scene_get_entity_mesh(object->scene, object->entity, &visible_render) != HENKA_SUCCESS ||
        (replacing && (object->preview_mesh == NULL || object->preview_render_mesh == NULL ||
            visible_render != object->preview_render_mesh)))
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    result = sandbox3d_authoring_evaluate_render(
        object, candidate, &candidate_render, &candidate_bounds);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    had_bounds = henka_scene_get_entity_local_bounds(
        object->scene, object->entity, &visible_bounds) == HENKA_SUCCESS;
    had_collider = sandbox3d_authoring_get_physics_collider(object, &visible_collider) == HENKA_SUCCESS &&
        object->physics_world != NULL && object->physics_body != HENKA_INVALID_PHYSICS_BODY_ID;
    result = henka_scene_set_entity_mesh(object->scene, object->entity, candidate_render);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_local_bounds(object->scene, object->entity, candidate_bounds);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_set_physics_bounds(object, &candidate_bounds);
    }
    if (result != HENKA_SUCCESS)
    {
        (void)henka_scene_set_entity_mesh(object->scene, object->entity, visible_render);
        if (had_bounds)
            (void)henka_scene_set_entity_local_bounds(object->scene, object->entity, visible_bounds);
        else
            (void)henka_scene_clear_entity_local_bounds(object->scene, object->entity);
        if (had_collider)
            sandbox3d_authoring_restore_physics_collider(object, &visible_collider);
        henka_mesh_destroy(candidate_render);
        return result;
    }
    if (replacing)
    {
        henka_authoring_mesh_destroy(object->preview_mesh);
        henka_mesh_destroy(object->preview_render_mesh);
    }
    else
    {
        object->preview_had_bounds = had_bounds;
        object->preview_previous_bounds = visible_bounds;
        object->preview_had_collider = had_collider;
        object->preview_previous_collider = visible_collider;
    }
    object->preview_active = true;
    object->preview_is_modifier = false;
    object->preview_is_region = false;
    object->preview_modifier_recipe = (henka_authoring_modifier_recipe){0};
    object->preview_is_sculpt = false;
    object->preview_sculpt_symmetry_axes=0U;
    object->preview_is_skin = false;
    if (!skin_refresh)
    {
        henka_skeleton_pose_destroy(&object->skin_preview_pose);
        henka_skeleton_pose_destroy(&object->skin_sample_scratch);
    }
    object->preview_mesh = candidate;
    object->preview_render_mesh = candidate_render;
    object->preview_selected_face = HENKA_AUTHORING_INVALID_ID;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_preview_candidate(
    sandbox3d_authoring_object* object,henka_authoring_mesh* candidate)
{
    return sandbox3d_authoring_preview_candidate_internal(object,candidate,false);
}

const henka_skeleton* sandbox3d_authoring_object_get_rig(const sandbox3d_authoring_object* object)
{return object?&object->rig:NULL;}

henka_result sandbox3d_authoring_object_set_rig(sandbox3d_authoring_object* object,
    const henka_skeleton* skeleton)
{
    if (!object || !henka_skeleton_validate(skeleton)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->preview_active || object->skin_binding) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0U;i<object->animation_slot_count;++i)
        if (object->animation_clips[i] && !henka_skeletal_rigs_match(skeleton,
            henka_skeletal_clip_get_skeleton(object->animation_clips[i]))) return HENKA_ERROR_INVALID_STATE;
    if (skeleton->count)
    {
        henka_skeleton_palette palette={0};
        const henka_result r=henka_skeleton_evaluate(skeleton,NULL,&palette);
        henka_skeleton_palette_destroy(&palette);
        if (r!=HENKA_SUCCESS) return r;
    }
    return henka_skeleton_clone(skeleton,&object->rig);
}

const henka_skin_binding* sandbox3d_authoring_object_get_skin_binding(
    const sandbox3d_authoring_object* object)
{return object?object->skin_binding:NULL;}

bool sandbox3d_authoring_object_skin_binding_is_current(const sandbox3d_authoring_object* object)
{return object && object->skin_binding && object->skin_bind_revision==object->geometry_revision;}

henka_result sandbox3d_authoring_object_bind_skin(sandbox3d_authoring_object* object,size_t influences)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->preview_active || object->skin_binding) return HENKA_ERROR_INVALID_STATE;
    henka_skin_binding* candidate=NULL;
    const henka_result r=henka_skin_binding_create(object->mesh,&object->rig,influences,&candidate);
    if (r==HENKA_SUCCESS)
    {
        object->skin_binding=candidate;
        object->skin_bind_revision=object->geometry_revision;
    }
    return r;
}

henka_result sandbox3d_authoring_object_save_binding(const sandbox3d_authoring_object* object,
    const char* path)
{
    if (!object || !path || !path[0]) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!object->skin_binding) return HENKA_ERROR_INVALID_STATE;
    return henka_skin_binding_save_file(object->skin_binding,path);
}

henka_result sandbox3d_authoring_object_create_from_binding_file(henka_engine* engine,
    henka_scene* scene,henka_entity entity,const char* path,size_t history_steps,
    sandbox3d_authoring_object** out_object)
{
    if (!out_object || *out_object || !path || !path[0] || !engine || !scene ||
        !sandbox3d_object_authoring_can_edit_entity(scene,entity))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skin_binding* binding=NULL;
    henka_result r=henka_skin_binding_load_file(path,&binding);
    henka_skeleton rig={0};
    sandbox3d_authoring_object* candidate=NULL;
    if (r==HENKA_SUCCESS)
        r=henka_skeleton_clone(henka_skin_binding_get_skeleton(binding),&rig);
    if (r==HENKA_SUCCESS)
        r=sandbox3d_authoring_object_create_from_mesh(engine,scene,entity,
            henka_skin_binding_get_rest_mesh(binding),history_steps,&candidate);
    if (r!=HENKA_SUCCESS)
    {
        henka_skeleton_destroy(&rig);
        henka_skin_binding_destroy(binding);
        return r;
    }
    candidate->rig=rig;
    candidate->skin_binding=binding;
    candidate->skin_bind_revision=candidate->geometry_revision;
    *out_object=candidate;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_unbind_skin(sandbox3d_authoring_object* object)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->startup_clip_enabled || object->preview_active || !object->skin_binding ||
        sandbox3d_authoring_object_has_weight_edit(object))
        return HENKA_ERROR_INVALID_STATE;
    henka_skin_binding_destroy(object->skin_binding);
    object->skin_binding=NULL;
    henka_skeleton_pose_destroy(&object->skin_sample_scratch);
    object->skin_bind_revision=0U;
    return HENKA_SUCCESS;
}

bool sandbox3d_authoring_object_has_weight_edit(const sandbox3d_authoring_object* object)
{return object && henka_skin_binding_weight_edit_active(object->skin_binding);}

static bool sandbox3d_weights_editable(const sandbox3d_authoring_object* object)
{
    return object && !object->preview_active &&
        sandbox3d_authoring_object_skin_binding_is_current(object);
}

henka_result sandbox3d_authoring_object_begin_weight_edit(sandbox3d_authoring_object* object)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_weights_editable(object)) return HENKA_ERROR_INVALID_STATE;
    return henka_skin_binding_begin_weight_edit(object->skin_binding);
}

henka_result sandbox3d_authoring_object_finish_weight_edit(sandbox3d_authoring_object* object,bool cancel)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_authoring_object_has_weight_edit(object)) return HENKA_ERROR_INVALID_STATE;
    return cancel?henka_skin_binding_cancel_weight_edit(object->skin_binding):
        henka_skin_binding_commit_weight_edit(object->skin_binding);
}

henka_result sandbox3d_authoring_object_undo_weights(sandbox3d_authoring_object* object)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_weights_editable(object)) return HENKA_ERROR_INVALID_STATE;
    return henka_skin_binding_undo_weights(object->skin_binding);
}

henka_result sandbox3d_authoring_object_redo_weights(sandbox3d_authoring_object* object)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_weights_editable(object)) return HENKA_ERROR_INVALID_STATE;
    return henka_skin_binding_redo_weights(object->skin_binding);
}

henka_result sandbox3d_authoring_object_clear_weight_history(sandbox3d_authoring_object* object)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_weights_editable(object)) return HENKA_ERROR_INVALID_STATE;
    return henka_skin_binding_clear_weight_history(object->skin_binding);
}

henka_result sandbox3d_authoring_object_paint_skin(sandbox3d_authoring_object* object,
    const henka_skin_brush* brush,size_t* changed)
{
    if (changed) *changed=0U;
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->preview_active || !sandbox3d_authoring_object_skin_binding_is_current(object))
        return HENKA_ERROR_INVALID_STATE;
    const bool owned=!sandbox3d_authoring_object_has_weight_edit(object);
    henka_result r=owned?sandbox3d_authoring_object_begin_weight_edit(object):HENKA_SUCCESS;
    if (r!=HENKA_SUCCESS) return r;
    r=henka_skin_binding_paint(object->skin_binding,brush,changed);
    if (owned)
    {
        const henka_result finish=sandbox3d_authoring_object_finish_weight_edit(object,r!=HENKA_SUCCESS);
        if (r==HENKA_SUCCESS) r=finish;
    }
    return r;
}

henka_result sandbox3d_authoring_object_set_skin_weights(sandbox3d_authoring_object* object,
    henka_authoring_vertex_id vertex,const henka_skin_weights* weights)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->preview_active || !sandbox3d_authoring_object_skin_binding_is_current(object))
        return HENKA_ERROR_INVALID_STATE;
    const bool owned=!sandbox3d_authoring_object_has_weight_edit(object);
    henka_result r=owned?sandbox3d_authoring_object_begin_weight_edit(object):HENKA_SUCCESS;
    if (r!=HENKA_SUCCESS) return r;
    r=henka_skin_binding_set_weights(object->skin_binding,vertex,weights);
    if (owned)
    {
        const henka_result finish=sandbox3d_authoring_object_finish_weight_edit(object,r!=HENKA_SUCCESS);
        if (r==HENKA_SUCCESS) r=finish;
    }
    return r;
}

bool sandbox3d_authoring_object_has_skin_preview(const sandbox3d_authoring_object* object)
{return object && object->preview_active && object->preview_is_skin;}

const henka_skeleton_pose* sandbox3d_authoring_object_borrow_skin_preview_pose(
    const sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_object_has_skin_preview(object)?&object->skin_preview_pose:NULL;
}

henka_result sandbox3d_authoring_object_get_skin_preview_pose(const sandbox3d_authoring_object* object,
    henka_skeleton_pose* out)
{
    if (!object || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_skeleton_pose* pose=sandbox3d_authoring_object_borrow_skin_preview_pose(object);
    if (!pose) return HENKA_ERROR_INVALID_STATE;
    return henka_skeleton_pose_clone(pose,out);
}

/* Publish the independent sampled pose only after the visible mesh,
 * bounds and collider succeed; recycle the prior pose as scratch. */
static henka_result sandbox3d_authoring_publish_skin_pose(sandbox3d_authoring_object* object,
    henka_skeleton_pose* requested)
{
    if (!object || !requested) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_authoring_object_skin_binding_is_current(object) ||
        (object->preview_active && !object->preview_is_skin)) return HENKA_ERROR_INVALID_STATE;
    henka_authoring_mesh* candidate=NULL;
    henka_result r=henka_skin_binding_evaluate(object->skin_binding,requested,&candidate);
    if (r==HENKA_SUCCESS)
        r=sandbox3d_authoring_preview_candidate_internal(object,candidate,true);
    if (r==HENKA_SUCCESS)
    {
        const henka_skeleton_pose previous=object->skin_preview_pose;
        object->preview_is_skin=true;
        object->skin_preview_pose=*requested;
        *requested=previous;
    }
    else henka_authoring_mesh_destroy(candidate);
    return r;
}

static henka_result sandbox3d_authoring_preview_skin_internal(sandbox3d_authoring_object* object,
    const henka_skeleton_pose* pose)
{
    if (!object || !pose) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_authoring_object_skin_binding_is_current(object) ||
        (object->preview_active && !object->preview_is_skin)) return HENKA_ERROR_INVALID_STATE;
    henka_skeleton_pose requested={0};
    henka_result r=henka_skeleton_pose_clone(pose,&requested);
    if (r==HENKA_SUCCESS) r=sandbox3d_authoring_publish_skin_pose(object,&requested);
    henka_skeleton_pose_destroy(&requested);
    return r;
}

henka_result sandbox3d_authoring_object_preview_skin(sandbox3d_authoring_object* object,
    const henka_skeleton_pose* pose)
{
    if (object && (object->joint_drag_preview || object->animation_player.playing || object->animation_player.incoming))
        return HENKA_ERROR_INVALID_STATE;
    const henka_result r=sandbox3d_authoring_preview_skin_internal(object,pose);
    if (r==HENKA_SUCCESS)
    {
        object->animation_player=(henka_skeletal_player){0};
        object->animation_fraction_ms=0.0;
    }
    return r;
}

static bool sandbox3d_authoring_clip_matches(const sandbox3d_authoring_object* object,
    const henka_skeletal_clip* clip)
{
    return object && object->skin_binding && clip &&
        henka_skeletal_rigs_match(henka_skin_binding_get_skeleton(object->skin_binding),
            henka_skeletal_clip_get_skeleton(clip));
}

henka_result sandbox3d_authoring_object_preview_clip(sandbox3d_authoring_object* object,
    const henka_skeletal_clip* clip,uint64_t tick,henka_skeletal_playback mode)
{
    if (!object || !clip) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_authoring_object_skin_binding_is_current(object)) return HENKA_ERROR_INVALID_STATE;
    if (!sandbox3d_authoring_clip_matches(object,clip)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->joint_drag_preview || object->animation_player.playing || object->animation_player.incoming)
        return HENKA_ERROR_INVALID_STATE;
    henka_skeleton_pose* pose=&object->skin_sample_scratch;
    henka_result r=henka_skeletal_clip_sample(clip,tick,mode,pose);
    if (r==HENKA_SUCCESS) r=sandbox3d_authoring_publish_skin_pose(object,pose);
    if (r==HENKA_SUCCESS)
    {
        object->animation_player=(henka_skeletal_player){0};
        object->animation_fraction_ms=0.0;
    }
    return r;
}

henka_result sandbox3d_authoring_object_preview_player(sandbox3d_authoring_object* object,
    const henka_skeletal_player* player)
{
    if (!object || !player) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_authoring_object_skin_binding_is_current(object)) return HENKA_ERROR_INVALID_STATE;
    if (!sandbox3d_authoring_clip_matches(object,player->active) ||
        (player->incoming && !sandbox3d_authoring_clip_matches(object,player->incoming)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->joint_drag_preview || object->animation_player.playing || object->animation_player.incoming)
        return HENKA_ERROR_INVALID_STATE;
    henka_skeleton_pose* pose=&object->skin_sample_scratch;
    henka_result r=henka_skeletal_player_sample(player,pose);
    if (r==HENKA_SUCCESS) r=sandbox3d_authoring_publish_skin_pose(object,pose);
    if (r==HENKA_SUCCESS)
    {
        object->animation_player=(henka_skeletal_player){0};
        object->animation_fraction_ms=0.0;
    }
    return r;
}

henka_result sandbox3d_authoring_object_advance_player(sandbox3d_authoring_object* object,
    henka_skeletal_player* player,uint64_t elapsed)
{
    if (!object || !player) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_authoring_object_skin_binding_is_current(object)) return HENKA_ERROR_INVALID_STATE;
    if (!sandbox3d_authoring_clip_matches(object,player->active) ||
        (player->incoming && !sandbox3d_authoring_clip_matches(object,player->incoming)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeletal_player candidate=*player;
    if (object->joint_drag_preview || object->animation_player.playing || object->animation_player.incoming)
        return HENKA_ERROR_INVALID_STATE;
    henka_skeleton_pose* pose=&object->skin_sample_scratch;
    henka_result r=henka_skeletal_player_advance(&candidate,elapsed,pose);
    if (r==HENKA_SUCCESS) r=sandbox3d_authoring_publish_skin_pose(object,pose);
    if (r==HENKA_SUCCESS)
    {
        object->animation_player=(henka_skeletal_player){0};
        object->animation_fraction_ms=0.0;
    }
    if (r==HENKA_SUCCESS) *player=candidate;
    return r;
}

static bool sandbox3d_animation_editable(const sandbox3d_authoring_object* object)
{
    return object && !object->joint_drag_preview && !object->animation_player.playing && !object->animation_player.incoming &&
        (!object->preview_active || object->preview_is_skin);
}

static void sandbox3d_animation_reset_player(sandbox3d_authoring_object* object)
{
    object->animation_player=(henka_skeletal_player){0};
    object->animation_fraction_ms=0.0;
}

henka_result sandbox3d_authoring_object_preview_joint_drag(sandbox3d_authoring_object* object,
    const henka_skeleton_pose* pose)
{
    if (!object || !pose) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->animation_player.playing || object->animation_player.incoming)
        return HENKA_ERROR_INVALID_STATE;
    const henka_result result=sandbox3d_authoring_preview_skin_internal(object,pose);
    if (result==HENKA_SUCCESS) object->joint_drag_preview=true;
    return result;
}

henka_result sandbox3d_authoring_object_finish_joint_drag(sandbox3d_authoring_object* object,
    const henka_skeleton_pose* baseline)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!object->joint_drag_preview || !object->preview_is_skin) return HENKA_ERROR_INVALID_STATE;
    const henka_result result=baseline
        ? sandbox3d_authoring_preview_skin_internal(object,baseline) : HENKA_SUCCESS;
    /* On failed restoration the last displayed pose remains a manual pose.
     * It must never advertise the old clip cursor. */
    if (!baseline || result!=HENKA_SUCCESS) sandbox3d_animation_reset_player(object);
    object->joint_drag_preview=false;
    return result;
}

size_t sandbox3d_authoring_object_get_clip_slot_count(const sandbox3d_authoring_object* object)
{
    return object ? object->animation_slot_count : 0U;
}

henka_result sandbox3d_authoring_object_append_clip_slot(sandbox3d_authoring_object* object)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object)) return HENKA_ERROR_INVALID_STATE;
    const size_t maximum = SIZE_MAX / sizeof(*object->animation_clips);
    if (object->animation_slot_count >= maximum) return HENKA_ERROR_LIMIT;
    if (object->animation_slot_count == object->animation_slot_capacity)
    {
        const size_t old = object->animation_slot_capacity;
        const size_t capacity = old > maximum / 2U ? maximum : old * 2U;
        size_t bytes;
        if (capacity <= old || !henka_checked_size_multiply(
                capacity, sizeof(*object->animation_clips), &bytes))
            return HENKA_ERROR_LIMIT;
        henka_skeletal_clip** next = henka_realloc(object->animation_clips, bytes);
        if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
        object->animation_clips = next;
        object->animation_slot_capacity = capacity;
    }
    object->animation_clips[object->animation_slot_count++] = NULL;
    return HENKA_SUCCESS;
}

size_t sandbox3d_authoring_object_get_clip_slot(const sandbox3d_authoring_object* object)
{return object?object->animation_slot:0U;}

const henka_skeletal_clip* sandbox3d_authoring_object_get_clip_at(const sandbox3d_authoring_object* object,size_t slot)
{return object && slot<object->animation_slot_count?object->animation_clips[slot]:NULL;}

henka_result sandbox3d_authoring_object_select_clip_slot(sandbox3d_authoring_object* object,size_t slot)
{
    if (!object || slot>=object->animation_slot_count) return HENKA_ERROR_INVALID_ARGUMENT;
    if (slot==object->animation_slot) return HENKA_SUCCESS;
    if (!sandbox3d_animation_editable(object)) return HENKA_ERROR_INVALID_STATE;
    if (object->preview_is_skin)
    {
        const henka_result r=sandbox3d_authoring_object_cancel_preview(object);
        if (r!=HENKA_SUCCESS) return r;
    }
    sandbox3d_animation_reset_player(object);
    object->animation_slot=slot;
    return HENKA_SUCCESS;
}

const henka_skeletal_clip* sandbox3d_authoring_object_get_clip(const sandbox3d_authoring_object* object)
{return object?object->animation_clips[object->animation_slot]:NULL;}

henka_result sandbox3d_authoring_object_create_clip(sandbox3d_authoring_object* object,uint32_t duration)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object) || object->animation_clips[object->animation_slot]) return HENKA_ERROR_INVALID_STATE;
    henka_skeletal_clip* clip=NULL;
    const henka_result r=henka_skeletal_clip_create(&object->rig,duration,&clip);
    if (r==HENKA_SUCCESS) object->animation_clips[object->animation_slot]=clip;
    return r;
}

henka_result sandbox3d_authoring_object_get_startup_clip(
    const sandbox3d_authoring_object* object,bool* enabled,size_t* slot,
    henka_skeletal_playback* mode)
{
    if(!object||!enabled||!slot||!mode)return HENKA_ERROR_INVALID_ARGUMENT;
    *enabled=object->startup_clip_enabled;
    *slot=object->startup_clip_slot;
    *mode=object->startup_clip_mode;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_set_startup_clip(
    sandbox3d_authoring_object* object,bool enabled,size_t slot,henka_skeletal_playback mode)
{
    if(!object || mode<HENKA_SKELETAL_CLAMP || mode>HENKA_SKELETAL_PING_PONG)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(!sandbox3d_animation_editable(object))return HENKA_ERROR_INVALID_STATE;
    if(enabled && (slot>=object->animation_slot_count || !object->animation_clips[slot] ||
        !sandbox3d_authoring_object_skin_binding_is_current(object) ||
        henka_skin_binding_weight_edit_active(object->skin_binding)))
        return HENKA_ERROR_INVALID_STATE;
    if (object->gait.fade_ms && (!enabled || slot!=object->gait.idle || mode!=HENKA_SKELETAL_LOOP))
        return HENKA_ERROR_INVALID_STATE;
    object->startup_clip_enabled=enabled;
    object->startup_clip_slot=enabled?slot:0U;
    object->startup_clip_mode=enabled?mode:HENKA_SKELETAL_CLAMP;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_discard_clip(sandbox3d_authoring_object* object)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object) || !object->animation_clips[object->animation_slot] ||
        sandbox3d_gait_uses(&object->gait,object->animation_slot) ||
        (object->startup_clip_enabled && object->startup_clip_slot==object->animation_slot)) return HENKA_ERROR_INVALID_STATE;
    sandbox3d_animation_reset_player(object);
    henka_skeletal_clip_destroy(object->animation_clips[object->animation_slot]);
    object->animation_clips[object->animation_slot]=NULL;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_load_clip(sandbox3d_authoring_object* object,const char* path)
{
    if (!object || !path) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object) || object->animation_clips[object->animation_slot]) return HENKA_ERROR_INVALID_STATE;
    henka_skeletal_clip* clip=NULL;
    henka_result r=henka_skeletal_clip_load_file(path,&clip);
    if (r==HENKA_SUCCESS && !henka_skeletal_rigs_match(&object->rig,henka_skeletal_clip_get_skeleton(clip)))
        r=HENKA_ERROR_INVALID_ARGUMENT;
    if (r==HENKA_SUCCESS) object->animation_clips[object->animation_slot]=clip;
    else henka_skeletal_clip_destroy(clip);
    return r;
}

henka_result sandbox3d_authoring_object_save_clip(const sandbox3d_authoring_object* object,const char* path)
{
    if (!object || !path) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!object->animation_clips[object->animation_slot]) return HENKA_ERROR_INVALID_STATE;
    return henka_skeletal_clip_save_file(object->animation_clips[object->animation_slot],path);
}

henka_result sandbox3d_authoring_object_add_clip_contact(sandbox3d_authoring_object* object,
    const henka_skeletal_contact* contact)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object) || !object->animation_clips[object->animation_slot])
        return HENKA_ERROR_INVALID_STATE;
    return henka_skeletal_clip_add_contact(object->animation_clips[object->animation_slot],contact);
}

henka_result sandbox3d_authoring_object_remove_clip_contact(sandbox3d_authoring_object* object,
    uint32_t effector,uint32_t start)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object) || !object->animation_clips[object->animation_slot])
        return HENKA_ERROR_INVALID_STATE;
    return henka_skeletal_clip_remove_contact(object->animation_clips[object->animation_slot],effector,start);
}

henka_result sandbox3d_authoring_object_set_clip_duration(sandbox3d_authoring_object* object,uint32_t duration)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object) || !object->animation_clips[object->animation_slot]) return HENKA_ERROR_INVALID_STATE;
    const henka_result r=henka_skeletal_clip_set_duration(object->animation_clips[object->animation_slot],duration);
    if (r==HENKA_SUCCESS) sandbox3d_animation_reset_player(object);
    return r;
}

henka_result sandbox3d_authoring_object_record_clip_key(sandbox3d_authoring_object* object,
    uint32_t bone,uint32_t tick,henka_skeletal_interpolation interpolation)
{
    if (!object || bone>=object->rig.count) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object) || !object->animation_clips[object->animation_slot]) return HENKA_ERROR_INVALID_STATE;
    henka_skeletal_key key={0};
    key.bone=bone;key.tick=tick;key.interpolation=interpolation;
    key.local=object->preview_is_skin?object->skin_preview_pose.local[bone]:object->rig.bones[bone].rest;
    const henka_result r=henka_skeletal_clip_set_key(object->animation_clips[object->animation_slot],&key);
    if (r==HENKA_SUCCESS) sandbox3d_animation_reset_player(object);
    return r;
}

henka_result sandbox3d_authoring_object_remove_clip_key(sandbox3d_authoring_object* object,uint32_t bone,uint32_t tick)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object) || !object->animation_clips[object->animation_slot]) return HENKA_ERROR_INVALID_STATE;
    const henka_result r=henka_skeletal_clip_remove_key(object->animation_clips[object->animation_slot],bone,tick);
    if (r==HENKA_SUCCESS) sandbox3d_animation_reset_player(object);
    return r;
}

henka_result sandbox3d_authoring_object_move_clip_key(sandbox3d_authoring_object* object,uint32_t bone,uint32_t from,uint32_t to)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_animation_editable(object) || !object->animation_clips[object->animation_slot]) return HENKA_ERROR_INVALID_STATE;
    const henka_result r=henka_skeletal_clip_move_key(object->animation_clips[object->animation_slot],bone,from,to);
    if (r==HENKA_SUCCESS) sandbox3d_animation_reset_player(object);
    return r;
}

bool sandbox3d_authoring_object_animation_playing(const sandbox3d_authoring_object* object)
{return object && object->animation_player.playing;}

henka_result sandbox3d_authoring_object_get_animation_player(const sandbox3d_authoring_object* object,
    henka_skeletal_player* out)
{
    if (!object || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->joint_drag_preview || !object->animation_player.active || !object->preview_is_skin) return HENKA_ERROR_INVALID_STATE;
    *out=object->animation_player;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_start_animation(sandbox3d_authoring_object* object,
    uint64_t tick,henka_skeletal_playback mode,bool playing)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->joint_drag_preview || object->animation_player.incoming || !object->animation_clips[object->animation_slot] ||
        !sandbox3d_authoring_object_skin_binding_is_current(object))
        return HENKA_ERROR_INVALID_STATE;
    if (!sandbox3d_authoring_clip_matches(object,object->animation_clips[object->animation_slot]))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeletal_player candidate={0};
    henka_skeleton_pose* pose=&object->skin_sample_scratch;
    henka_result r=henka_skeletal_player_start(&candidate,object->animation_clips[object->animation_slot],mode,tick,playing,pose);
    if (r==HENKA_SUCCESS) r=sandbox3d_authoring_publish_skin_pose(object,pose);
    if (r==HENKA_SUCCESS)
    {
        object->animation_player=candidate;
        object->animation_fraction_ms=0.0;
    }
    return r;
}

henka_result sandbox3d_authoring_object_crossfade_clip(sandbox3d_authoring_object* object,
    size_t target,henka_skeletal_playback mode,uint64_t tick,uint64_t fade_duration)
{
    if (!object || target>=object->animation_slot_count || !fade_duration)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->joint_drag_preview || !object->preview_is_skin || !object->animation_player.active ||
        object->animation_player.incoming || !sandbox3d_authoring_object_skin_binding_is_current(object))
        return HENKA_ERROR_INVALID_STATE;
    const henka_skeletal_clip* clip=object->animation_clips[target];
    if (!clip || clip==object->animation_player.active) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeletal_player candidate=object->animation_player;
    henka_skeleton_pose* pose=&object->skin_sample_scratch;
    henka_result r=henka_skeletal_player_transition(&candidate,clip,mode,tick,fade_duration,pose);
    if (r==HENKA_SUCCESS) r=henka_skeletal_player_set_playing(&candidate,true);
    if (r==HENKA_SUCCESS) r=sandbox3d_authoring_publish_skin_pose(object,pose);
    if (r==HENKA_SUCCESS) object->animation_player=candidate;
    return r;
}

henka_result sandbox3d_authoring_object_resume_animation(sandbox3d_authoring_object* object)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->joint_drag_preview || !object->preview_is_skin || !object->animation_player.active ||
        !sandbox3d_authoring_object_skin_binding_is_current(object)) return HENKA_ERROR_INVALID_STATE;
    return henka_skeletal_player_set_playing(&object->animation_player,true);
}

henka_result sandbox3d_authoring_object_pause_animation(sandbox3d_authoring_object* object)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->joint_drag_preview || !object->animation_player.active) return HENKA_ERROR_INVALID_STATE;
    return henka_skeletal_player_set_playing(&object->animation_player,false);
}

henka_result sandbox3d_authoring_object_tick_animation(sandbox3d_authoring_object* object,double seconds)
{
    if (!object || !isfinite(seconds) || seconds<0.0) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!object->animation_player.playing) return HENKA_SUCCESS;
    if (!object->preview_is_skin || !sandbox3d_authoring_object_skin_binding_is_current(object))
        return HENKA_ERROR_INVALID_STATE;
    const double total=object->animation_fraction_ms+seconds*HENKA_SKELETAL_TICKS_PER_SECOND;
    /* UINT64_MAX rounds upward to 2^64 in binary64. Check before conversion. */
    if (!isfinite(total) || total>=18446744073709551616.0)
        return HENKA_ERROR_NUMERIC_RANGE;
    const uint64_t elapsed=(uint64_t)floor(total);
    if (!elapsed)
    {
        object->animation_fraction_ms=total;
        return HENKA_SUCCESS;
    }
    henka_skeletal_player candidate=object->animation_player;
    henka_skeleton_pose* pose=&object->skin_sample_scratch;
    henka_result r=henka_skeletal_player_advance(&candidate,elapsed,pose);
    if (r==HENKA_SUCCESS) r=sandbox3d_authoring_publish_skin_pose(object,pose);
    if (r==HENKA_SUCCESS)
    {
        object->animation_player=candidate;
        object->animation_fraction_ms=total-(double)elapsed;
        for (size_t i=0U;i<object->animation_slot_count;++i)
            if (object->animation_clips[i]==candidate.active)
            {object->animation_slot=i;break;}
    }
    return r;
}

static henka_result sandbox3d_authoring_commit_preview_internal(
    sandbox3d_authoring_object* object,
    const henka_authoring_face_id* face_ids, size_t face_count,
    const uint32_t* result_ids, size_t result_count,
    sandbox3d_authoring_selection_mode result_mode, uint32_t active_id)
{
    henka_authoring_mesh* previous_mesh;
    henka_mesh* previous_render_mesh;
    sandbox3d_authoring_face_selection_plan selection_plan = {0};
    sandbox3d_authoring_selection_resize_plan resize_plan = {0};
    sandbox3d_authoring_component_selection_snapshot next_selection = {0};
    uint64_t next_geometry_revision = 0U;
    const henka_authoring_face_id selected_before = object != NULL
        ? object->selected_face
        : HENKA_AUTHORING_INVALID_ID;
    const bool allow_selection_fallback = object != NULL &&
        (object->selected_face != HENKA_AUTHORING_INVALID_ID ||
         object->selected_face_count > 0U ||
         object->preview_selected_face != HENKA_AUTHORING_INVALID_ID);
    const henka_authoring_face_id selected_after = object != NULL &&
        object->preview_selected_face != HENKA_AUTHORING_INVALID_ID
        ? object->preview_selected_face
        : object != NULL ? object->selected_face : HENKA_AUTHORING_INVALID_ID;
    bool selection_history_ready = false;
    henka_result result;

    if (object == NULL || !object->preview_active ||
        object->preview_mesh == NULL || object->preview_render_mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->preview_is_skin) return HENKA_ERROR_INVALID_STATE;
    result=sandbox3d_authoring_prepare_selection_checkpoint(object);
    if (result!=HENKA_SUCCESS) return result;
    result = sandbox3d_authoring_next_geometry_revision(
        object, &next_geometry_revision);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (face_ids != NULL)
    {
        size_t bytes;
        const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(object->preview_mesh);
        if (object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
            face_count == 0U || face_count > desc.max_faces ||
            !henka_checked_size_multiply(face_count, sizeof(*face_ids), &bytes))
            return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t i = 0U; i < face_count; ++i)
            if ((i > 0U && face_ids[i - 1U] >= face_ids[i]) ||
                henka_authoring_mesh_get_face(object->preview_mesh, face_ids[i]) == NULL)
                return HENKA_ERROR_INVALID_ARGUMENT;
        selection_plan.slot_capacity = desc.max_faces;
        result = sandbox3d_authoring_selection_build_resized(
            object->preview_mesh, SANDBOX3D_AUTHORING_SELECTION_FACE,
            face_ids, face_count, desc.max_faces, &selection_plan.bits,
            &selection_plan.word_count, &selection_plan.ids,
            &selection_plan.capacity, &selection_plan.count);
        if (result == HENKA_SUCCESS && selection_plan.count != face_count)
            result = HENKA_ERROR_INVALID_STATE;
        if (result == HENKA_SUCCESS)
        {
            selection_plan.selected_face = face_ids[0U];
            selection_plan.active_component_id = face_ids[0U];
            selection_plan.ready = true;
            next_selection.ids = henka_malloc(bytes);
            if (next_selection.ids == NULL) result = HENKA_ERROR_OUT_OF_MEMORY;
            else
            {
                memcpy(next_selection.ids, face_ids, bytes);
                next_selection.mode = SANDBOX3D_AUTHORING_SELECTION_FACE;
                next_selection.active_component_id = face_ids[0U];
                next_selection.count = face_count;
                next_selection.valid = true;
            }
        }
    }
    else
    {
        result = sandbox3d_authoring_prepare_selection_repair(
            object, object->preview_mesh, selected_after, allow_selection_fallback,
            &selection_plan);
    }
    if (result == HENKA_SUCCESS && result_ids != NULL)
    {
        const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(object->preview_mesh);
        const size_t slots = result_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX
            ? desc.max_vertices : desc.max_edges;
        size_t bytes = 0U;
        bool active_found = false;
        if ((result_mode != SANDBOX3D_AUTHORING_SELECTION_VERTEX &&
             result_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE) ||
            result_count == 0U || result_count > slots ||
            !henka_checked_size_multiply(result_count, sizeof(*result_ids), &bytes))
            result = HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t i = 0U; result == HENKA_SUCCESS && i < result_count; ++i)
        {
            size_t slot;
            if ((i > 0U && result_ids[i - 1U] >= result_ids[i]) ||
                sandbox3d_authoring_component_slot(object->preview_mesh,result_mode,
                    result_ids[i],&slot) != HENKA_SUCCESS || slot >= slots)
                result = HENKA_ERROR_INVALID_ARGUMENT;
            if (result_ids[i] == active_id) active_found = true;
        }
        if (!active_found) result = HENKA_ERROR_INVALID_ARGUMENT;
        if (result == HENKA_SUCCESS)
        {
            sandbox3d_authoring_component_resize_plan* plan =
                result_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX
                    ? &resize_plan.vertices : &resize_plan.edges;
            plan->slot_capacity = slots;
            result = sandbox3d_authoring_selection_build_resized(
                object->preview_mesh, result_mode, result_ids, result_count, slots,
                &plan->bits, &plan->word_count, &plan->ids, &plan->id_capacity, &plan->count);
            if (result == HENKA_SUCCESS && plan->count != result_count)
                result = HENKA_ERROR_INVALID_STATE;
            if (result == HENKA_SUCCESS)
            {
                plan->ready = true;
                next_selection.ids = henka_malloc(bytes);
                if (next_selection.ids == NULL) result = HENKA_ERROR_OUT_OF_MEMORY;
                else
                {
                    memcpy(next_selection.ids, result_ids, bytes);
                    next_selection.mode = result_mode;
                    next_selection.active_component_id = active_id;
                    next_selection.count = result_count;
                    next_selection.valid = true;
                }
            }
        }
    }
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_prepare_selection_resize(
            object, object->preview_mesh, selection_plan.ready, &resize_plan);
    if (result == HENKA_SUCCESS)
    {
        if (object->component_selection_history != NULL &&
            object->selection_history_cursor < object->selection_history_capacity)
        {
            result = sandbox3d_authoring_capture_component_selection_history_slot(
                object, object->selection_history_cursor);
            selection_history_ready = result == HENKA_SUCCESS;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_history_checkpoint(
            object->history, object->preview_mesh);
    }
    if (result != HENKA_SUCCESS)
    {
        sandbox3d_authoring_destroy_face_selection_plan(&selection_plan);
        sandbox3d_authoring_destroy_selection_resize_plan(&resize_plan);
        sandbox3d_authoring_destroy_component_selection_snapshot(&next_selection);
        return result;
    }
    previous_mesh = object->mesh;
    previous_render_mesh = object->render_mesh;
    object->mesh = object->preview_mesh;
    object->render_mesh = object->preview_render_mesh;
    object->geometry_revision = next_geometry_revision;
    object->preview_active = false;
    object->joint_drag_preview=false;
    object->preview_is_modifier = false;
    object->preview_is_region = false;
    object->preview_modifier_recipe = (henka_authoring_modifier_recipe){0};
    object->preview_is_sculpt = false;
    object->preview_sculpt_symmetry_axes=0U;
    object->preview_is_skin = false;
    henka_skeleton_pose_destroy(&object->skin_preview_pose);
    henka_skeleton_pose_destroy(&object->skin_sample_scratch);
    object->preview_mesh = NULL;
    object->preview_render_mesh = NULL;
    object->preview_had_bounds = false;
    object->preview_had_collider = false;
    if (object->preview_selected_face != HENKA_AUTHORING_INVALID_ID)
    {
        object->selected_face = object->preview_selected_face;
    }
    object->preview_selected_face = HENKA_AUTHORING_INVALID_ID;
    sandbox3d_authoring_commit_selection_resize(object, &resize_plan);
    if (selection_plan.ready)
    {
        sandbox3d_authoring_commit_face_selection_plan(object, &selection_plan);
    }
    else
    {
        sandbox3d_authoring_remove_invalid_component_selection(object);
        sandbox3d_authoring_repair_selected_face_identity(
            object, selected_after, allow_selection_fallback);
    }
    if (result_ids != NULL)
    {
        object->selection_mode = result_mode;
        object->active_component_id = active_id;
    }
    henka_authoring_mesh_destroy(previous_mesh);
    henka_mesh_destroy(previous_render_mesh);
    if (selection_history_ready)
    {
        sandbox3d_authoring_commit_selection_history(
            object, selected_before, object->selected_face);
        if (next_selection.valid)
        {
            object->component_selection_history[object->selection_history_cursor] = next_selection;
            next_selection = (sandbox3d_authoring_component_selection_snapshot){0};
        }
    }
    sandbox3d_authoring_destroy_component_selection_snapshot(&next_selection);
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_commit_preview(sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_commit_preview_internal(object, NULL, 0U, NULL, 0U, SANDBOX3D_AUTHORING_SELECTION_VERTEX, HENKA_AUTHORING_INVALID_ID);
}

henka_result sandbox3d_authoring_object_commit_preview_with_face_selection(
    sandbox3d_authoring_object* object,
    const henka_authoring_face_id* face_ids, size_t face_count)
{
    if (face_ids == NULL || face_count == 0U) return HENKA_ERROR_INVALID_ARGUMENT;
    return sandbox3d_authoring_commit_preview_internal(object, face_ids, face_count, NULL, 0U, SANDBOX3D_AUTHORING_SELECTION_VERTEX, HENKA_AUTHORING_INVALID_ID);
}

henka_result sandbox3d_authoring_object_commit_preview_with_vertex_selection(
    sandbox3d_authoring_object* object,
    const henka_authoring_vertex_id* vertex_ids, size_t vertex_count)
{
    if (vertex_ids == NULL || vertex_count == 0U) return HENKA_ERROR_INVALID_ARGUMENT;
    return sandbox3d_authoring_commit_preview_internal(object, NULL, 0U, vertex_ids, vertex_count, SANDBOX3D_AUTHORING_SELECTION_VERTEX, vertex_ids[0U]);
}

henka_result sandbox3d_authoring_object_commit_preview_with_edge_selection(
    sandbox3d_authoring_object* object,
    const henka_authoring_edge_id* edge_ids, size_t edge_count, henka_authoring_edge_id active_id)
{
    if (edge_ids == NULL || edge_count == 0U) return HENKA_ERROR_INVALID_ARGUMENT;
    return sandbox3d_authoring_commit_preview_internal(object, NULL, 0U, edge_ids, edge_count,
        SANDBOX3D_AUTHORING_SELECTION_EDGE, active_id);
}

henka_result sandbox3d_authoring_object_cancel_preview(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_cancel_preview_internal(object);
}

henka_result sandbox3d_authoring_object_recover_quads(
    sandbox3d_authoring_object* object,
    float minimum_normal_dot,
    float minimum_diagonal_ratio,
    float uv_epsilon,
    size_t* out_recovered_pairs)
{
    henka_authoring_mesh* candidate = NULL;
    size_t recovered_pairs = 0U;
    henka_result result;

    if (out_recovered_pairs != NULL)
    {
        *out_recovered_pairs = 0U;
    }

    if (object == NULL || out_recovered_pairs == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_authoring_mesh_recover_quads(
        candidate,
        minimum_normal_dot,
        minimum_diagonal_ratio,
        uv_epsilon,
        &recovered_pairs);

    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
        return result;
    }

    if (recovered_pairs == 0U)
    {
        henka_authoring_mesh_destroy(candidate);
        return HENKA_SUCCESS;
    }

    result = sandbox3d_authoring_publish_candidate(
        object,
        candidate,
        true,
        HENKA_AUTHORING_INVALID_ID);

    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
        return result;
    }

    sandbox3d_authoring_object_clear_component_selection(object);

    *out_recovered_pairs = recovered_pairs;
    return HENKA_SUCCESS;
}
henka_result sandbox3d_authoring_object_face_loop(
    const sandbox3d_authoring_object* object,
    henka_authoring_face_id face_id,
    const henka_authoring_vertex_id** out_vertices,
    size_t* out_count)
{
    const henka_authoring_face* face;
    henka_authoring_mesh_desc desc;
    size_t corner;

    if (out_vertices != NULL) *out_vertices = NULL;
    if (out_count != NULL) *out_count = 0U;
    if (object == NULL || object->mesh == NULL || out_vertices == NULL ||
        out_count == NULL || face_id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    desc = henka_authoring_mesh_get_desc(object->mesh);
    face = henka_authoring_mesh_get_face(object->mesh, face_id);
    if (face == NULL || !face->active || face->vertices == NULL ||
        face->corner_count < 3U || face->corner_count > desc.max_face_corners)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_authoring_vertex_id vertex_id = face->vertices[corner];
        size_t previous;
        if (vertex_id == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_get_vertex(object->mesh, vertex_id) == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (previous = 0U; previous < corner; ++previous)
        {
            if (face->vertices[previous] == vertex_id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    *out_vertices = face->vertices;
    *out_count = face->corner_count;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_get_face_ordered_corners(
    const sandbox3d_authoring_object* object,
    henka_authoring_face_id face_id,
    henka_authoring_vertex_id* out_vertices,
    size_t vertex_capacity,
    size_t* out_count)
{
    const henka_authoring_vertex_id* vertices;
    size_t count;
    if (out_count != NULL) *out_count = 0U;
    if (out_vertices == NULL || out_count == NULL ||
        sandbox3d_authoring_object_face_loop(object, face_id, &vertices, &count) != HENKA_SUCCESS ||
        count > vertex_capacity)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    memcpy(out_vertices, vertices, count * sizeof(*vertices));
    *out_count = count;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_get_render_material_region_range(
    const sandbox3d_authoring_object* object,
    uint32_t* out_min_region,
    uint32_t* out_max_region)
{
    if (object == NULL || object->render_mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_mesh_get_material_region_range(
        object->render_mesh, out_min_region, out_max_region);
}

henka_authoring_face_id sandbox3d_authoring_object_get_selected_face(const sandbox3d_authoring_object* object)
{
    return object == NULL ? HENKA_AUTHORING_INVALID_ID : object->selected_face;
}

uint32_t sandbox3d_authoring_object_get_active_component_id(
    const sandbox3d_authoring_object* object)
{
    return object == NULL ? HENKA_AUTHORING_INVALID_ID : object->active_component_id;
}

void sandbox3d_authoring_object_set_selection_mode(
    sandbox3d_authoring_object* object,
    sandbox3d_authoring_selection_mode mode)
{
    if (object == NULL || mode < SANDBOX3D_AUTHORING_SELECTION_VERTEX ||
        mode > SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return;
    }
    if (object->selection_mode == mode)
    {
        return;
    }
    object->selection_mode = mode;
    /* Geometry may have been edited while this domain was inactive. Rebuild
     * its membership bits from surviving logical IDs before exposing its
     * cached selection to the editor or any subsequent modeling operation. */
    object->active_component_id = mode == SANDBOX3D_AUTHORING_SELECTION_FACE
        ? object->selected_face : HENKA_AUTHORING_INVALID_ID;
    sandbox3d_authoring_remove_invalid_component_selection(object);
    if (!sandbox3d_authoring_current_selection_contains(
            object, object->active_component_id))
    {
        size_t count = 0U;
        const uint32_t* ids = sandbox3d_authoring_selected_ids_const(object, &count);
        object->active_component_id = count > 0U && ids != NULL
            ? ids[0U]
            : HENKA_AUTHORING_INVALID_ID;
    }
    if (mode == SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        object->selected_face = (henka_authoring_face_id)object->active_component_id;
    }
}

sandbox3d_authoring_selection_mode sandbox3d_authoring_object_get_selection_mode(
    const sandbox3d_authoring_object* object)
{
    return object == NULL ? SANDBOX3D_AUTHORING_SELECTION_FACE : object->selection_mode;
}

void sandbox3d_authoring_object_clear_component_selection(
    sandbox3d_authoring_object* object)
{
    if (object == NULL) return;
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        sandbox3d_authoring_selection_clear(
            object->selected_vertex_bits,
            object->selected_vertex_word_count,
            &object->selected_vertex_count);
    else if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
        sandbox3d_authoring_selection_clear(
            object->selected_edge_bits,
            object->selected_edge_word_count,
            &object->selected_edge_count);
    else
    {
        sandbox3d_authoring_selection_clear(
            object->selected_face_bits,
            object->selected_face_word_count,
            &object->selected_face_count);
        object->selected_face = HENKA_AUTHORING_INVALID_ID;
    }
    object->active_component_id = HENKA_AUTHORING_INVALID_ID;
}

size_t sandbox3d_authoring_object_get_selected_component_count(
    const sandbox3d_authoring_object* object)
{
    size_t count = 0U;
    (void)sandbox3d_authoring_selected_ids_const(object, &count);
    return count;
}

henka_result sandbox3d_authoring_object_reserve_component_selection_capacity(
    sandbox3d_authoring_object* object,
    size_t required_count)
{
    if (object == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        return sandbox3d_authoring_selection_reserve_ids(
            &object->selected_vertices,
            &object->selected_vertex_capacity,
            required_count,
            object->selected_vertex_slot_capacity);
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return sandbox3d_authoring_selection_reserve_ids(
            &object->selected_edges,
            &object->selected_edge_capacity,
            required_count,
            object->selected_edge_slot_capacity);
    }
    return sandbox3d_authoring_selection_reserve_ids(
        &object->selected_faces,
        &object->selected_face_capacity,
        required_count,
        object->selected_face_slot_capacity);
}

henka_result sandbox3d_authoring_object_get_selected_component_at(
    const sandbox3d_authoring_object* object,
    size_t ordinal,
    uint32_t* out_id)
{
    size_t count;
    const uint32_t* ids;
    if (out_id != NULL) *out_id = HENKA_AUTHORING_INVALID_ID;
    ids = sandbox3d_authoring_selected_ids_const(object, &count);
    if (ids == NULL || out_id == NULL || ordinal >= count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_id = ids[ordinal];
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_select_component(
    sandbox3d_authoring_object* object,
    uint32_t component_id,
    bool additive)
{
    uint64_t* bits;
    size_t word_count;
    size_t slot_capacity;
    uint32_t** ids;
    size_t* id_capacity;
    size_t* count;
    henka_result result;

    if (object == NULL || component_id == HENKA_AUTHORING_INVALID_ID ||
        !sandbox3d_authoring_current_component_active(object, component_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        bits = object->selected_vertex_bits;
        word_count = object->selected_vertex_word_count;
        slot_capacity = object->selected_vertex_slot_capacity;
        ids = &object->selected_vertices;
        id_capacity = &object->selected_vertex_capacity;
        count = &object->selected_vertex_count;
    }
    else if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        bits = object->selected_edge_bits;
        word_count = object->selected_edge_word_count;
        slot_capacity = object->selected_edge_slot_capacity;
        ids = &object->selected_edges;
        id_capacity = &object->selected_edge_capacity;
        count = &object->selected_edge_count;
    }
    else
    {
        bits = object->selected_face_bits;
        word_count = object->selected_face_word_count;
        slot_capacity = object->selected_face_slot_capacity;
        ids = &object->selected_faces;
        id_capacity = &object->selected_face_capacity;
        count = &object->selected_face_count;
    }
    size_t physical_slot;
    if (!bits || sandbox3d_authoring_component_slot(
            object->mesh, object->selection_mode, component_id, &physical_slot) != HENKA_SUCCESS ||
        physical_slot >= slot_capacity || physical_slot / 64U >= word_count ||
        *count > slot_capacity)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!additive && !sandbox3d_authoring_selection_contains(
            object->mesh,
            object->selection_mode,
            bits,
            word_count,
            component_id))
    {
        result = sandbox3d_authoring_selection_reserve_ids(
            ids, id_capacity, 1U, slot_capacity);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }
    if (!additive)
    {
        sandbox3d_authoring_selection_clear(bits, word_count, count);
    }
    result = sandbox3d_authoring_selection_add(
        object->mesh,
        object->selection_mode,
        bits,
        word_count,
        slot_capacity,
        ids,
        id_capacity,
        count,
        component_id);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        object->selected_face = (henka_authoring_face_id)component_id;
    }
    object->active_component_id = component_id;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_replace_component_selection(
    sandbox3d_authoring_object* object,
    const uint32_t* component_ids,
    size_t component_count,
    uint32_t active_component_id)
{
    bool active_found = component_count == 0U &&
        active_component_id == HENKA_AUTHORING_INVALID_ID;
    size_t index;

    if (object == NULL ||
        (component_count > 0U && component_ids == NULL))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < component_count; ++index)
    {
        if (component_ids[index] == active_component_id)
        {
            active_found = true;
            break;
        }
    }
    if (!active_found)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_authoring_replace_current_selection(
        object, component_ids, component_count, active_component_id);
}

henka_result sandbox3d_authoring_object_record_current_selection(
    sandbox3d_authoring_object* object)
{
    if (object == NULL || object->component_selection_history == NULL ||
        object->selection_history_cursor >= object->selection_history_capacity)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_authoring_capture_component_selection_history_slot(
        object, object->selection_history_cursor);
}

static henka_vec3 sandbox3d_authoring_transform_point(
    henka_transform transform,
    henka_vec3 point)
{
    point.x *= transform.scale.x;
    point.y *= transform.scale.y;
    point.z *= transform.scale.z;
    return henka_vec3_add(transform.position, henka_quat_rotate_vec3(transform.rotation, point));
}

/* Measure pointer proximity and ray depth independently. The tolerance
 * remains the established editor envelope; ranking within it follows aim,
 * rather than letting a nearby but off-axis component steal the click. */
static bool sandbox3d_authoring_ray_point_distance(
    henka_ray ray, henka_vec3 point, float maximum_distance,
    float* out_distance, double* out_score)
{
    const double d[3]={ray.direction.x,ray.direction.y,ray.direction.z};
    const double w[3]={(double)point.x-ray.origin.x,(double)point.y-ray.origin.y,
        (double)point.z-ray.origin.z};
    const double a=d[0]*d[0]+d[1]*d[1]+d[2]*d[2];
    if (!isfinite(a) || !(a>0.0)) return false;
    const double t=(w[0]*d[0]+w[1]*d[1]+w[2]*d[2])/a;
    if (!isfinite(t) || t<0.0 || t>maximum_distance) return false;
    const double x=w[0]-t*d[0],y=w[1]-t*d[1],z=w[2]-t*d[2];
    const double error=sqrt(x*x+y*y+z*z),tolerance=.18+t*.018;
    if (!isfinite(error) || error>tolerance) return false;
    if (out_distance) *out_distance=(float)t;
    if (out_score) *out_score=error/tolerance;
    return true;
}

static bool sandbox3d_authoring_ray_segment_distance(
    henka_ray ray, henka_vec3 first, henka_vec3 second, float maximum_distance,
    float* out_distance, double* out_score)
{
    const double d[3]={ray.direction.x,ray.direction.y,ray.direction.z};
    const double v[3]={(double)second.x-first.x,(double)second.y-first.y,(double)second.z-first.z};
    const double w[3]={(double)ray.origin.x-first.x,(double)ray.origin.y-first.y,
        (double)ray.origin.z-first.z};
    const double a=d[0]*d[0]+d[1]*d[1]+d[2]*d[2],c=v[0]*v[0]+v[1]*v[1]+v[2]*v[2];
    if (!isfinite(a) || !(a>0.0) || !isfinite(c)) return false;
    if (!(c>0.0)) return sandbox3d_authoring_ray_point_distance(ray,first,maximum_distance,out_distance,out_score);
    const double b=d[0]*v[0]+d[1]*v[1]+d[2]*v[2],
        d0=d[0]*w[0]+d[1]*w[1]+d[2]*w[2],e=v[0]*w[0]+v[1]*w[1]+v[2]*w[2];
    const double cross[3]={d[1]*v[2]-d[2]*v[1],d[2]*v[0]-d[0]*v[2],d[0]*v[1]-d[1]*v[0]};
    const double denom=cross[0]*cross[0]+cross[1]*cross[1]+cross[2]*cross[2];
    double u;
    if (denom<=16.0*DBL_EPSILON*a*c)
    {
        /* Parallel segments have a continuum of closest ray points. Use
         * the closest nonnegative depth on the finite segment, not the
         * sign-reversed projection of the origin relative to its endpoint. */
        const double t0=-d0/a,t1=(b-d0)/a;
        if (fmax(t0,t1)<0.0 || fmin(t0,t1)>maximum_distance) return false;
        const double t=fmax(0.0,fmin(t0,t1));
        u=b!=0.0?(a*t+d0)/b:0.0;
    }
    else
    {
        u=(a*e-b*d0)/denom;
    }
    u=fmin(1.0,fmax(0.0,u));
    /* Once the segment parameter is clamped, recompute its ray projection.
     * Reusing the unconstrained line intersection gave incorrect depths at
     * segment endpoints and could reject an otherwise valid edge. */
    const double t=(b*u-d0)/a;
    if (!isfinite(t) || t<0.0 || t>maximum_distance) return false;
    const double x=w[0]+t*d[0]-u*v[0],y=w[1]+t*d[1]-u*v[1],z=w[2]+t*d[2]-u*v[2];
    const double error=sqrt(x*x+y*y+z*z),tolerance=.14+t*.014;
    if (!isfinite(error) || error>tolerance) return false;
    if (out_distance) *out_distance=(float)t;
    if (out_score) *out_score=error/tolerance;
    return true;
}

/* Normal component selection ignores faces incident to that component:
 * screen-space proximity can hit the interior of a slanted incident face
 * before its corner/edge, but independent faces must block the selection. */
typedef struct sandbox3d_authoring_face_ray_exclusion
{
    henka_authoring_vertex_id vertex;
    const henka_authoring_edge* edge;
} sandbox3d_authoring_face_ray_exclusion;

static bool sandbox3d_authoring_face_ray_excluded(
    const henka_authoring_face* face,
    const sandbox3d_authoring_face_ray_exclusion* exclusion)
{
    if (!exclusion) return false;
    if (exclusion->edge)
    {
        for (size_t i=0U;i<exclusion->edge->face_count;++i)
            if (exclusion->edge->faces[i]==face->id) return true;
    }
    else for (size_t i=0U;i<face->corner_count;++i)
        if (face->vertices[i]==exclusion->vertex) return true;
    return false;
}

static henka_result sandbox3d_authoring_object_find_face_component_filtered(
    const henka_authoring_mesh* mesh,
    henka_ray ray,
    henka_transform transform,
    float maximum_distance,
    uint32_t* out_component_id,
    float* out_surface_distance, henka_vec2* out_uv, bool allow_boundary_fallback,
    const sandbox3d_authoring_face_ray_exclusion* exclusion,
    const size_t* face_slots,size_t face_slot_count,
    sandbox3d_authoring_component_accept_fn accept,void* context)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    henka_authoring_face_id nearest_face = HENKA_AUTHORING_INVALID_ID;
    float nearest_distance = maximum_distance;
    size_t face_slot;

    for (size_t i=0U;i<(face_slots?face_slot_count:desc.max_faces);++i)
    {
        face_slot=face_slots?face_slots[i]:i;
        henka_authoring_face_id face_id;
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) == HENKA_SUCCESS
                ? henka_authoring_mesh_get_face(mesh, face_id)
                : NULL;
        size_t corner;
        if (face == NULL || face->vertices == NULL || face->corner_count < 3U ||
            face->corner_count > desc.max_face_corners ||
            sandbox3d_authoring_face_ray_excluded(face,exclusion) ||
            (accept && !accept(context,face_id)))
        {
            continue;
        }
        henka_authoring_triangle_corners* triangles = NULL;
        const henka_result tessellation = henka_authoring_mesh_face_tessellation(mesh, face_id, &triangles);
        if (tessellation != HENKA_SUCCESS) return tessellation;
        for (corner = 0; corner < face->corner_count - 2U; ++corner)
        {
            const henka_authoring_triangle_corners tri = henka_authoring_triangle_at(triangles, corner);
            const henka_authoring_vertex* first = henka_authoring_mesh_get_vertex(
                mesh, face->vertices[tri.corner[0]]);
            const henka_authoring_vertex* second = henka_authoring_mesh_get_vertex(
                mesh, face->vertices[tri.corner[1]]);
            const henka_authoring_vertex* third = henka_authoring_mesh_get_vertex(
                mesh, face->vertices[tri.corner[2]]);
            henka_vec2 weights;
            float distance;
            if (first != NULL && second != NULL && third != NULL &&
                henka_ray_intersects_triangle(
                    ray,
                    sandbox3d_authoring_transform_point(transform, first->position),
                    sandbox3d_authoring_transform_point(transform, second->position),
                    sandbox3d_authoring_transform_point(transform, third->position),
                    nearest_distance,
                    &distance, &weights))
            {
                if (out_uv)
                {
                    const henka_vec2 uv[3] = {face->uvs[tri.corner[0]],
                        face->uvs[tri.corner[1]], face->uvs[tri.corner[2]]};
                    const float w = 1.0f - weights.x - weights.y;
                    out_uv->x = w*uv[0].x + weights.x*uv[1].x + weights.y*uv[2].x;
                    out_uv->y = w*uv[0].y + weights.x*uv[1].y + weights.y*uv[2].y;
                }
                /* A blocker query only needs one exact unrelated surface
                 * strictly before the candidate. Ordinary face pick keeps
                 * searching for the nearest hit and retains its semantics. */
                if (exclusion)
                {
                    *out_component_id=face->id;
                    if (out_surface_distance) *out_surface_distance=distance;
                    henka_free(triangles);
                    return HENKA_SUCCESS;
                }
                nearest_distance = distance;
                nearest_face = face->id;
            }
        }
        henka_free(triangles);
    }

    if (out_surface_distance && (!allow_boundary_fallback || nearest_face != HENKA_AUTHORING_INVALID_ID))
    {
        if (nearest_face == HENKA_AUTHORING_INVALID_ID) return HENKA_ERROR_UNKNOWN;
        *out_surface_distance=nearest_distance;
        *out_component_id=nearest_face;
        return HENKA_SUCCESS;
    }
    if (nearest_face == HENKA_AUTHORING_INVALID_ID)
    {
        float nearest_edge_distance = maximum_distance;
        for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
        {
            henka_authoring_face_id face_id;
            const henka_authoring_face* face =
                henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) == HENKA_SUCCESS
                    ? henka_authoring_mesh_get_face(mesh, face_id)
                    : NULL;
            size_t corner;
            if (face == NULL || face->vertices == NULL || face->corner_count < 3U ||
                face->corner_count > desc.max_face_corners ||
                (accept && !accept(context,face_id)))
            {
                continue;
            }
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                const size_t next_corner = (corner + 1U) % face->corner_count;
                const henka_authoring_vertex* first = henka_authoring_mesh_get_vertex(
                    mesh, face->vertices[corner]);
                const henka_authoring_vertex* second = henka_authoring_mesh_get_vertex(
                    mesh, face->vertices[next_corner]);
                float edge_distance;
                if (first != NULL && second != NULL &&
                    sandbox3d_authoring_ray_segment_distance(
                        ray,
                        sandbox3d_authoring_transform_point(transform, first->position),
                        sandbox3d_authoring_transform_point(transform, second->position),
                        nearest_edge_distance,
                        &edge_distance,NULL))
                {
                    nearest_edge_distance = edge_distance;
                    nearest_face = face->id;
                }
            }
        }
        nearest_distance = nearest_edge_distance;
    }
    if (nearest_face == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_UNKNOWN;
    }
    *out_component_id = nearest_face;
    if (out_surface_distance) *out_surface_distance = nearest_distance;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_object_find_face_component(
    const henka_authoring_mesh* mesh,henka_ray ray,henka_transform transform,float maximum_distance,
    uint32_t* out_component_id,float* out_surface_distance,henka_vec2* out_uv,
    bool allow_boundary_fallback,const sandbox3d_authoring_face_ray_exclusion* exclusion)
{
    return sandbox3d_authoring_object_find_face_component_filtered(mesh,ray,transform,
        maximum_distance,out_component_id,out_surface_distance,out_uv,allow_boundary_fallback,exclusion,NULL,0U,NULL,NULL);
}

struct sandbox3d_weight_stroke_segment
{
    henka_vec2 previous;
    henka_vec2 current;
    size_t samples;
    size_t consumed;
    henka_camera camera;
    henka_skin_brush brush;
    int width;
    int height;
};

henka_result sandbox3d_weight_stroke_enqueue(sandbox3d_weight_stroke_queue* queue,
    henka_vec2 previous,henka_vec2 current,bool initial,const henka_camera* camera,
    int width,int height,const henka_skin_brush* brush,float spacing,bool* added)
{
    if (!queue || !added || !camera || !brush || width<=0 || height<=0 ||
        !isfinite(spacing) || !(spacing>0.0f) ||
        !isfinite(previous.x) || !isfinite(previous.y) ||
        !isfinite(current.x) || !isfinite(current.y))
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t samples=1U;
    if (!initial)
    {
        const double dx=(double)current.x-previous.x;
        const double dy=(double)current.y-previous.y;
        const double distance=sqrt(dx*dx+dy*dy);
        if (distance<(double)spacing)
        {
            *added=false;
            return HENKA_SUCCESS;
        }
        const double requested=ceil(distance/(double)spacing);
        /* Avoid undefined float-to-integer conversion; this is the
         * representation boundary, not an arbitrary sample quota. */
        if (requested>=(double)SIZE_MAX) return HENKA_ERROR_LIMIT;
        samples=(size_t)requested;
    }

    if (queue->count==queue->capacity)
    {
        size_t required,capacity,bytes;
        if (!henka_checked_size_add(queue->count,1U,&required) ||
            !henka_checked_capacity(queue->capacity,required,8U,
                SIZE_MAX/sizeof(*queue->segments),&capacity) ||
            !henka_checked_size_multiply(capacity,sizeof(*queue->segments),&bytes))
            return HENKA_ERROR_LIMIT;
        sandbox3d_weight_stroke_segment* next=henka_malloc(bytes);
        if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
        for (size_t i=0U;i<queue->count;++i)
        {
            /* The ring stores count <= capacity, with at most one wrap. */
            const size_t until_wrap=queue->capacity-queue->head;
            next[i]=queue->segments[i<until_wrap?queue->head+i:i-until_wrap];
        }
        henka_free(queue->segments);
        queue->segments=next;
        queue->capacity=capacity;
        queue->head=0U;
    }
    const size_t until_wrap=queue->capacity-queue->head;
    const size_t tail=queue->count<until_wrap?queue->head+queue->count:queue->count-until_wrap;
    queue->segments[tail]=(sandbox3d_weight_stroke_segment){
        previous,current,samples,0U,*camera,*brush,width,height};
    ++queue->count;
    *added=true;
    return HENKA_SUCCESS;
}

bool sandbox3d_weight_stroke_peek(const sandbox3d_weight_stroke_queue* queue,
    sandbox3d_weight_stroke_sample* sample)
{
    if (!queue || !sample || !queue->count) return false;
    const sandbox3d_weight_stroke_segment* segment=&queue->segments[queue->head];
    henka_vec2 point=segment->current;
    if (segment->consumed+1U<segment->samples)
    {
        const double t=(double)(segment->consumed+1U)/(double)segment->samples;
        point=(henka_vec2){
            (float)((double)segment->previous.x+((double)segment->current.x-segment->previous.x)*t),
            (float)((double)segment->previous.y+((double)segment->current.y-segment->previous.y)*t)};
    }
    *sample=(sandbox3d_weight_stroke_sample){
        point,segment->camera,segment->brush,segment->width,segment->height};
    return true;
}

void sandbox3d_weight_stroke_consume(sandbox3d_weight_stroke_queue* queue)
{
    if (!queue || !queue->count) return;
    sandbox3d_weight_stroke_segment* segment=&queue->segments[queue->head];
    if (++segment->consumed==segment->samples)
    {
        --queue->count;
        queue->head=queue->count?(queue->head+1U==queue->capacity?0U:queue->head+1U):0U;
    }
}

void sandbox3d_weight_stroke_clear(sandbox3d_weight_stroke_queue* queue)
{
    if (!queue) return;
    henka_free(queue->segments);
    *queue=(sandbox3d_weight_stroke_queue){0};
}

/* Reuse the renderer's exact material, visibility, transform and depth
 * policy for face picking and brushes. Programmatic callers without a set
 * scene camera select LOD relative to their supplied ray origin. */
static henka_result sandbox3d_authoring_test_surface_visibility(
    const sandbox3d_authoring_object* object, henka_ray ray, float distance)
{
    if (!(distance > 0.0f)) return HENKA_SUCCESS;
    henka_camera camera;
    if (henka_scene_get_camera(object->scene, &camera) != HENKA_SUCCESS)
    {
        camera = henka_camera_create_perspective(1.0f, 1.0f, 0.1f, 100.0f);
        camera.position = ray.origin;
    }
    henka_entity excluded = HENKA_INVALID_ENTITY;
    (void)henka_scene_find_entity_by_tag(object->scene, "ground", &excluded);
    henka_scene_occlusion_sample sample = {ray, distance, false};
    const henka_result result = henka_scene_test_opaque_occlusion(
        object->scene, &camera, object->entity, excluded, &sample, 1U);
    if (result != HENKA_SUCCESS) return result;
    return sample.occluded ? HENKA_ERROR_UNKNOWN : HENKA_SUCCESS;
}

static henka_result sandbox3d_query_prepared_faces(
    const sandbox3d_authoring_object* object, sandbox3d_authoring_occlusion* prepared,
    henka_ray ray, henka_transform transform, float maximum_distance, uint32_t* out_component_id,
    float* out_distance, henka_vec2* uv, bool boundary);

static henka_result sandbox3d_surface_hit(sandbox3d_authoring_occlusion* prepared, bool sculpt, const sandbox3d_authoring_object* object,
    henka_ray ray,float maximum_distance,henka_vec3* out_point, henka_vec2* uv, henka_authoring_face_id* face_id)
{
    if (!object || !out_point || !isfinite(maximum_distance) || maximum_distance<=0.0f ||
        !sandbox3d_authoring_finite_vec3(ray.origin) || !sandbox3d_authoring_finite_vec3(ray.direction))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->preview_active && !(sculpt && object->preview_is_sculpt))
        return HENKA_ERROR_INVALID_STATE;
    const float length=henka_vec3_length(ray.direction);
    if (!isfinite(length) || length<=0.000001f) return HENKA_ERROR_INVALID_ARGUMENT;
    ray.direction=henka_vec3_scale(ray.direction,1.0f/length);
    henka_transform transform;
    if (henka_scene_get_entity_world_transform(object->scene,object->entity,&transform)!=HENKA_SUCCESS ||
        !sandbox3d_authoring_finite_vec3(transform.scale) ||
        fabsf(transform.scale.x)<0.000001f || fabsf(transform.scale.y)<0.000001f ||
        fabsf(transform.scale.z)<0.000001f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    uint32_t face=HENKA_AUTHORING_INVALID_ID;
    float distance=0.0f;
    henka_vec2 hit_uv={0};
    henka_result r = prepared
        ? sandbox3d_query_prepared_faces(object, prepared, ray, transform, maximum_distance,
            &face, &distance, uv ? &hit_uv : NULL, false)
        : HENKA_ERROR_OUT_OF_MEMORY;
    if (r == HENKA_ERROR_OUT_OF_MEMORY)
        r = sandbox3d_authoring_object_find_face_component(
            object->preview_active ? object->preview_mesh : object->mesh, ray, transform,
            maximum_distance, &face, &distance, uv ? &hit_uv : NULL, false, NULL);
    if (r!=HENKA_SUCCESS) return r;
    const henka_result visibility = sandbox3d_authoring_test_surface_visibility(object, ray, distance);
    if (visibility != HENKA_SUCCESS) return visibility;
    const henka_vec3 world=henka_vec3_add(ray.origin,henka_vec3_scale(ray.direction,distance));
    const henka_quat q=transform.rotation;
    const henka_quat inverse={-q.x,-q.y,-q.z,q.w};
    const henka_vec3 local=henka_quat_rotate_vec3(inverse,henka_vec3_subtract(world,transform.position));
    const henka_vec3 center={local.x/transform.scale.x,local.y/transform.scale.y,local.z/transform.scale.z};
    if (!sandbox3d_authoring_finite_vec3(center)) return HENKA_ERROR_NUMERIC_RANGE;
    if (uv) *uv = hit_uv;
    if (face_id) *face_id=face;
    *out_point=center;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_surface_uv(const sandbox3d_authoring_object* object,
    henka_ray ray, float maximum_distance, henka_vec2* output)
{
    if (!output) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_vec3 point;
    henka_vec2 uv = {0};
    henka_result r = sandbox3d_surface_hit(NULL, false, object, ray, maximum_distance, &point, &uv, NULL);
    if (r != HENKA_SUCCESS) return r;
    if (!isfinite(uv.x) || !isfinite(uv.y)) return HENKA_ERROR_NUMERIC_RANGE;
    *output = uv;
    return HENKA_SUCCESS;
}

bool sandbox3d_authoring_paint_uses_default_uv0(const sandbox3d_authoring_object* object)
{
    henka_material material;
    const henka_material_asset* asset = NULL;
    uint64_t revision;
    bool overridden;
    if (!object || henka_scene_get_entity_material_asset(object->scene, object->entity, &asset) != HENKA_SUCCESS ||
        henka_scene_get_entity_material_asset_state(object->scene, object->entity, &revision, &overridden) != HENKA_SUCCESS)
        return false;
    /* A newly bound or refreshed shared asset can differ from the scene's
     * cached material until its next frame refresh. Use the definition. */
    const henka_result result = asset && !overridden
        ? henka_assets_get_material_asset_material(asset, &material)
        : henka_scene_get_entity_material(object->scene, object->entity, &material);
    return result == HENKA_SUCCESS && material.base_color_uv_set == 0;
}

static bool sandbox3d_projection_matches(const sandbox3d_projection_stroke* stroke,
    sandbox3d_authoring_object* object)
{
    sandbox3d_paint* paint = sandbox3d_authoring_paint(object);
    henka_transform world;
    return paint && sandbox3d_authoring_paint_uses_default_uv0(object) &&
        stroke->paint_owner==(uintptr_t)paint &&
        henka_scene_get_entity_world_transform(object->scene,object->entity,&world)==HENKA_SUCCESS &&
        memcmp(&world,&stroke->world_at_press,sizeof(world))==0 &&
        stroke->paint_revision==paint->edit_revision &&
        !sandbox3d_authoring_object_has_preview(object) &&
        stroke->owner == sandbox3d_authoring_object_get_entity(object) &&
        stroke->revision == sandbox3d_authoring_object_get_geometry_revision(object) &&
        paint->active == stroke->layer && paint->fill_mode == stroke->fill && paint->radius == stroke->radius &&
        !sandbox3d_layer_hidden(paint, paint->active) &&
        memcmp(&stroke->initial, sandbox3d_active_tile(paint), sizeof(stroke->initial)) == 0;
}

static henka_result sandbox3d_projection_sample_prepared(
    sandbox3d_authoring_occlusion* prepared, sandbox3d_projection_stroke* stroke,
    sandbox3d_authoring_object* object, henka_ray ray, float maximum_distance, unsigned ink)
{
    if (!stroke || !object || ink >= 16U) return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_paint* paint = sandbox3d_authoring_paint(object);
    if (!sandbox3d_authoring_paint_uses_default_uv0(object) ||
        sandbox3d_layer_hidden(paint, paint->active) ||
        (stroke->active && (stroke->ink != ink || !sandbox3d_projection_matches(stroke, object))))
        return HENKA_ERROR_INVALID_STATE;
    if (stroke->active && stroke->fill) return HENKA_SUCCESS;
    henka_vec3 point;
    henka_vec2 uv = {0};
    henka_authoring_face_id face = HENKA_AUTHORING_INVALID_ID;
    henka_result r = sandbox3d_surface_hit(prepared, false, object, ray, maximum_distance, &point, &uv, &face);
    if (r != HENKA_SUCCESS)
    {
        stroke->connected = false;
        return r;
    }
    /* This atlas owns only the entity's default base-color material. A
     * separately bound region must never write its UVs into that atlas.
     * Reuse the checked face only while stroke ownership/revision matches. */
    if (henka_authoring_mesh_get_material_slot_count(object->mesh) > 1U &&
        !(stroke->active && stroke->connected && stroke->face == face))
    {
        const henka_authoring_face* source = henka_authoring_mesh_get_face(object->mesh, face);
        henka_authoring_material_slot_id slot;
        if (!source) return HENKA_ERROR_INVALID_STATE;
        r = henka_authoring_mesh_get_region_material_slot(object->mesh, source->material_region, &slot);
        if (r != HENKA_SUCCESS) return r;
        if (slot != HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID)
        {
            stroke->connected = false;
            return stroke->active ? HENKA_ERROR_UNKNOWN : HENKA_ERROR_INVALID_STATE;
        }
    }
    if (!isfinite(uv.x) || !isfinite(uv.y)) return HENKA_ERROR_NUMERIC_RANGE;
    if (!stroke->active)
    {
        /* Parent motion can change the projection without touching the mesh revision. */
        if (henka_scene_get_entity_world_transform(object->scene,object->entity,
                &stroke->world_at_press)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_STATE;
        stroke->paint_owner=(uintptr_t)paint;
        stroke->paint_revision=paint->edit_revision;
        stroke->initial = *sandbox3d_active_tile(paint);
        stroke->candidate = stroke->initial;
        stroke->owner = sandbox3d_authoring_object_get_entity(object);
        stroke->revision = sandbox3d_authoring_object_get_geometry_revision(object);
        stroke->layer = paint->active;
        stroke->ink = ink;
        stroke->fill = paint->fill_mode;
        stroke->radius = paint->radius;
        stroke->connected = false;
    }
    /* Repeat in texture space before flipping the atlas row. Use double
     * precision to keep negative coordinates near zero in the last cell. */
    const int x = (int)fmod(floor((double)uv.x * SANDBOX3D_TILE), SANDBOX3D_TILE);
    const int y = (int)fmod(floor((double)uv.y * SANDBOX3D_TILE), SANDBOX3D_TILE);
    const int column = x < 0 ? SANDBOX3D_TILE+x : x;
    const int row = SANDBOX3D_TILE-1-(y < 0 ? SANDBOX3D_TILE+y : y);
    /* A face boundary may be a seam. Never connect across a missed hit
     * or a repeat boundary by drawing a chord through unrelated texels. */
    const bool join = stroke->connected && stroke->face == face &&
        floorf(stroke->uv.x) == floorf(uv.x) && floorf(stroke->uv.y) == floorf(uv.y);
    const bool valid = stroke->fill
        ? sandbox3d_paint_fill(&stroke->candidate, column, row, ink)
        : sandbox3d_paint_brush(&stroke->candidate, join ? stroke->column : column,
            join ? stroke->row : row, column, row, ink, stroke->radius);
    if (!valid) return HENKA_ERROR_INVALID_STATE;
    stroke->column = column;
    stroke->row = row;
    stroke->face = face;
    stroke->uv = uv;
    stroke->connected = true;
    stroke->active = true;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_projection_sample(sandbox3d_projection_stroke* stroke,
    sandbox3d_authoring_object* object, henka_ray ray, float maximum_distance, unsigned ink)
{
    return sandbox3d_projection_sample_prepared(NULL, stroke, object, ray, maximum_distance, ink);
}

static size_t sandbox3d_segment_steps(int width,int height,henka_vec2 start,henka_vec2 end)
{
    if (!(start.x>=0 && start.x<(double)width && start.y>=0 && start.y<(double)height &&
          end.x>=0 && end.x<(double)width && end.y>=0 && end.y<(double)height)) return 0;
    const double dx=(double)end.x-start.x,dy=(double)end.y-start.y;
    return (size_t)fmax(1.0,ceil(fmax(fabs(dx),fabs(dy))));
}

static henka_vec2 sandbox3d_segment_point(henka_vec2 start,henka_vec2 end,size_t i,size_t steps)
{
    if (i==steps) return end;
    const double t=(double)i/(double)steps;
    return (henka_vec2){(float)(start.x+((double)end.x-start.x)*t),
        (float)(start.y+((double)end.y-start.y)*t)};
}

henka_result sandbox3d_projection_segment(sandbox3d_projection_stroke* stroke,
    sandbox3d_authoring_object* object, const henka_camera* camera, int width, int height,
    henka_vec2 start, henka_vec2 end, unsigned ink)
{
    if (!stroke || !object || !camera) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t span=sandbox3d_segment_steps(width,height,start,end);
    if (!span) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t steps=stroke->active && !stroke->fill ? span : 1U;
    /* One segment owns this index. It cannot outlive a geometry or parent
     * edit, and every pixel still runs the exact UV and scene depth tests. */
    sandbox3d_authoring_occlusion* prepared = NULL;
    if (steps > 1U && object->mesh && !object->preview_active && ink < 16U &&
        sandbox3d_projection_matches(stroke, object) &&
        henka_authoring_mesh_get_counts(object->mesh).faces > 8U)
    {
        /* A single leaf cannot prune individual faces. Preparation is
         * optional. On failure the normal source walk remains authoritative. */
        (void)sandbox3d_authoring_occlusion_prepare(object, &prepared);
    }
    henka_result r = HENKA_SUCCESS;
    for (size_t i=1U;i<=steps;++i)
    {
        const henka_vec2 point=sandbox3d_segment_point(start,end,i,steps);
        henka_ray ray={0};
        /* A screen brush can only address the rendered camera segment. */
        float maximum_distance=0.0f;
        r=henka_camera_screen_pick_segment(camera,width,height,point,&ray,&maximum_distance);
        if (r!=HENKA_SUCCESS) break;
        r=sandbox3d_projection_sample_prepared(prepared,stroke,object,ray,maximum_distance,ink);
        if (r==HENKA_ERROR_UNKNOWN && stroke->active) { r=HENKA_SUCCESS; continue; }
        if (r!=HENKA_SUCCESS) break;
    }
    sandbox3d_authoring_occlusion_destroy(prepared);
    return r;
}

henka_result sandbox3d_sculpt_segment(sandbox3d_sculpt_capture* stroke,
    sandbox3d_authoring_object* object,henka_vec2 start,henka_vec2 end,bool final)
{
    if (!stroke || !object || !stroke->active || stroke->owner!=object->entity ||
        stroke->revision!=sandbox3d_authoring_object_get_geometry_revision(object) ||
        stroke->live!=object->preview_active ||
        (stroke->live && (!object->preview_is_sculpt ||
            stroke->symmetry_axes!=object->preview_sculpt_symmetry_axes)))
        return HENKA_ERROR_INVALID_STATE;
    const int width=stroke->bounds.width,height=stroke->bounds.height;
    const size_t steps=sandbox3d_segment_steps(width,height,start,end);
    if (!steps) return HENKA_ERROR_INVALID_ARGUMENT;
    const bool deferred=stroke->has_deferred_center;
    const henka_vec3 previous_endpoint=stroke->deferred_center;
    const size_t before=stroke->count;
    henka_result r=HENKA_SUCCESS;
    /* Capture against the surface displayed at frame start. Do not raycast
     * against partially evaluated edits or interpolate across empty space. */
    for (size_t i=1;i<=steps;++i)
    {
        const henka_vec2 pixel=sandbox3d_segment_point(start,end,i,steps);
        henka_ray ray={0};
        henka_vec3 center={0};
        float maximum_distance=0.0f;
        r=henka_camera_screen_pick_segment(&stroke->camera,width,height,pixel,&ray,&maximum_distance);
        if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_sculpt_hit(object,ray,maximum_distance,&center);
        if (r==HENKA_SUCCESS) r=sandbox3d_sculpt_sample(stroke,center,final && i==steps);
        if (r!=HENKA_SUCCESS) break;
    }
    if (r==HENKA_SUCCESS && stroke->count>before)
    {
        const henka_authoring_mesh* source=stroke->live ? object->preview_mesh : object->mesh;
        r=sandbox3d_preview_sculpt_from(source,object,stroke->samples+before,stroke->count-before,stroke->symmetry_axes,NULL);
        if (r==HENKA_SUCCESS) stroke->live=sandbox3d_authoring_object_has_sculpt_preview(object);
    }
    if (r!=HENKA_SUCCESS)
    {
        stroke->count=before;
        stroke->has_deferred_center=deferred;
        stroke->deferred_center=previous_endpoint;
    }
    return r;
}

henka_result sandbox3d_projection_commit(sandbox3d_projection_stroke* stroke,
    sandbox3d_authoring_object* object)
{
    if (!stroke || !object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!stroke->active) return HENKA_ERROR_INVALID_STATE;
    stroke->active = false;
    if (!sandbox3d_projection_matches(stroke, object)) return HENKA_ERROR_INVALID_STATE;
    return sandbox3d_paint_commit(sandbox3d_authoring_paint(object), &stroke->candidate);
}

henka_result sandbox3d_authoring_project_ink(sandbox3d_authoring_object* object,
    henka_ray ray, float maximum_distance, unsigned ink)
{
    sandbox3d_projection_stroke stroke = {0};
    henka_result r = sandbox3d_projection_sample(&stroke, object, ray, maximum_distance, ink);
    return r == HENKA_SUCCESS ? sandbox3d_projection_commit(&stroke, object) : r;
}

henka_result sandbox3d_authoring_object_surface_point(const sandbox3d_authoring_object* object,
    henka_ray ray,float maximum_distance,henka_vec3* out_point)
{
    return sandbox3d_surface_hit(NULL, false, object, ray, maximum_distance, out_point, NULL, NULL);
}

henka_result sandbox3d_authoring_object_sculpt_hit(const sandbox3d_authoring_object* object,
    henka_ray ray, float maximum_distance, henka_vec3* out_point)
{
    return sandbox3d_surface_hit(NULL, true, object, ray, maximum_distance, out_point, NULL, NULL);
}

henka_result sandbox3d_authoring_object_paint_skin_ray(sandbox3d_authoring_object* object,
    henka_ray ray,float maximum_distance,const henka_skin_brush* brush,size_t* changed)
{
    if (changed) *changed=0U;
    if (!object || !brush) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!sandbox3d_authoring_object_skin_binding_is_current(object)) return HENKA_ERROR_INVALID_STATE;
    henka_skin_brush dab=*brush;
    const henka_result result=sandbox3d_authoring_object_surface_point(object,ray,maximum_distance,&dab.center);
    if (result!=HENKA_SUCCESS) return result;
    return sandbox3d_authoring_object_paint_skin(object,&dab,changed);
}

henka_result sandbox3d_authoring_object_paint_skin_screen_sample(sandbox3d_authoring_object* object,
    const sandbox3d_weight_stroke_sample* sample,size_t* changed)
{
    if(changed)*changed=0U;
    if(!object||!sample)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_ray ray={0};
    float maximum_distance=0.0f;
    const henka_result r=henka_camera_screen_pick_segment(&sample->camera,sample->width,sample->height,
        sample->point,&ray,&maximum_distance);
    return r==HENKA_SUCCESS ? sandbox3d_authoring_object_paint_skin_ray(object,ray,maximum_distance,&sample->brush,changed) : r;
}

henka_result sandbox3d_authoring_object_find_face_surface_distance(
    const sandbox3d_authoring_object* object,henka_ray ray,float maximum_distance,
    uint32_t* out_component_id,float* out_distance,
    sandbox3d_authoring_component_accept_fn accept,void* context)
{
    if(!out_component_id||!out_distance) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_component_id=HENKA_AUTHORING_INVALID_ID;
    henka_transform transform;
    if(!object||!object->mesh||!isfinite(maximum_distance)||maximum_distance<=0||
       !sandbox3d_authoring_finite_vec3(ray.origin)||!sandbox3d_authoring_finite_vec3(ray.direction)||
       henka_vec3_length(ray.direction)<=0.000001f||
       henka_scene_get_entity_transform(object->scene,object->entity,&transform)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    ray.direction=henka_vec3_normalize(ray.direction);
    return sandbox3d_authoring_object_find_face_component_filtered(object->mesh,ray,transform,
        maximum_distance,out_component_id,out_distance,NULL,false,NULL,NULL,0U,accept,context);
}

henka_result sandbox3d_authoring_object_find_component_distance_filtered(
    const sandbox3d_authoring_object* object,
    henka_ray ray,
    float maximum_distance,
    uint32_t* out_component_id, float* out_distance,
    sandbox3d_authoring_component_accept_fn accept,void* context)
{
    henka_transform transform;
    henka_authoring_mesh_desc desc;
    uint32_t nearest_id = HENKA_AUTHORING_INVALID_ID;
    float nearest_distance = maximum_distance;
    double nearest_score = DBL_MAX;
    size_t slot;

    if (out_component_id == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_component_id = HENKA_AUTHORING_INVALID_ID;
    if (object == NULL || object->mesh == NULL || !isfinite(maximum_distance) ||
        maximum_distance <= 0.0f || !sandbox3d_authoring_finite_vec3(ray.origin) ||
        !sandbox3d_authoring_finite_vec3(ray.direction) ||
        henka_vec3_length(ray.direction) <= 0.000001f ||
        henka_scene_get_entity_transform(object->scene, object->entity, &transform) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    ray.direction = henka_vec3_normalize(ray.direction);
    desc = henka_authoring_mesh_get_desc(object->mesh);
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return sandbox3d_authoring_object_find_face_component_filtered(
            object->mesh,ray,transform,maximum_distance,out_component_id,out_distance,NULL,true,NULL,NULL,0U,accept,context);
    }
    for (slot = 0U; slot < desc.max_vertices &&
        object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX; ++slot)
    {
        henka_authoring_vertex_id vertex_id;
        const henka_authoring_vertex* vertex =
            henka_authoring_mesh_get_vertex_id_at(object->mesh, slot, &vertex_id) == HENKA_SUCCESS
                ? henka_authoring_mesh_get_vertex(object->mesh, vertex_id)
                : NULL;
        float distance;
        double score;
        if (vertex != NULL && sandbox3d_authoring_ray_point_distance(
                ray,
                sandbox3d_authoring_transform_point(transform, vertex->position),
                maximum_distance,
                &distance,&score) &&
            (score<nearest_score || (score==nearest_score &&
                (distance<nearest_distance || (distance==nearest_distance && vertex_id<nearest_id)))) &&
            (!accept || accept(context,vertex_id)))
        {
            nearest_score=score;
            nearest_distance = distance;
            nearest_id = vertex_id;
        }
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        for (slot = 0U; slot < desc.max_edges; ++slot)
        {
            henka_authoring_edge_id edge_id;
            const henka_authoring_edge* edge =
                henka_authoring_mesh_get_edge_id_at(object->mesh, slot, &edge_id) == HENKA_SUCCESS
                    ? henka_authoring_mesh_get_edge(object->mesh, edge_id)
                    : NULL;
            const henka_authoring_vertex* first;
            const henka_authoring_vertex* second;
            float distance;
            double score;
            if (edge == NULL ||
                (first = henka_authoring_mesh_get_vertex(object->mesh, edge->vertices[0])) == NULL ||
                (second = henka_authoring_mesh_get_vertex(object->mesh, edge->vertices[1])) == NULL)
            {
                continue;
            }
            if (sandbox3d_authoring_ray_segment_distance(
                    ray,
                    sandbox3d_authoring_transform_point(transform, first->position),
                    sandbox3d_authoring_transform_point(transform, second->position),
                    maximum_distance,
                    &distance,&score) &&
                (score<nearest_score || (score==nearest_score &&
                    (distance<nearest_distance || (distance==nearest_distance && edge_id<nearest_id)))) &&
                (!accept || accept(context,edge_id)))
            {
                nearest_score=score;
                nearest_distance = distance;
                nearest_id = edge_id;
            }
        }
    }
    if (nearest_id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_UNKNOWN;
    }
    *out_component_id = nearest_id;
    if (out_distance) *out_distance = nearest_distance;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_find_component_distance(
    const sandbox3d_authoring_object* object,henka_ray ray,float maximum_distance,
    uint32_t* out_component_id,float* out_distance)
{
    return sandbox3d_authoring_object_find_component_distance_filtered(object,ray,maximum_distance,
        out_component_id,out_distance,NULL,NULL);
}

/* Gesture-local source acceleration. Leaves retain stable logical face IDs
 * and borrow the source positions. Only non-fan tessellations keep original
 * corner offsets; convex/warped fan faces allocate no triangle arrays. */
typedef struct sandbox3d_authoring_occlusion_face
{
    henka_authoring_face_id id;
    uint32_t slot;
    henka_authoring_triangle_corners* tessellation;
    float lo[3],hi[3];
    double normal_lo[3],normal_hi[3];
} sandbox3d_authoring_occlusion_face;

typedef struct sandbox3d_authoring_occlusion_node
{
    float lo[3],hi[3];
    double normal_lo[3],normal_hi[3];
    size_t start,count,right;
} sandbox3d_authoring_occlusion_node;

struct sandbox3d_authoring_occlusion
{
    const sandbox3d_authoring_object* owner;
    const henka_authoring_mesh* mesh;
    uint64_t revision;
    henka_transform transform;
    sandbox3d_authoring_occlusion_face* faces;
    sandbox3d_authoring_occlusion_node* nodes;
    size_t face_count,node_count,bytes;
    size_t* face_slots;
};

static int sandbox3d_authoring_occlusion_compare(const sandbox3d_authoring_occlusion_face* a,
    const sandbox3d_authoring_occlusion_face* b,size_t axis)
{
    const double left=(double)a->lo[axis]+a->hi[axis],right=(double)b->lo[axis]+b->hi[axis];
    if (left<right) return -1;
    if (left>right) return 1;
    return a->id<b->id?-1:a->id>b->id?1:0;
}
#define SANDBOX3D_OCCLUSION_COMPARE_AXIS(name,axis) \
static int name(const void* first,const void* second) \
{ return sandbox3d_authoring_occlusion_compare(first,second,axis); }
SANDBOX3D_OCCLUSION_COMPARE_AXIS(sandbox3d_authoring_occlusion_compare_x,0)
SANDBOX3D_OCCLUSION_COMPARE_AXIS(sandbox3d_authoring_occlusion_compare_y,1)
SANDBOX3D_OCCLUSION_COMPARE_AXIS(sandbox3d_authoring_occlusion_compare_z,2)
#undef SANDBOX3D_OCCLUSION_COMPARE_AXIS

static void sandbox3d_authoring_occlusion_build(sandbox3d_authoring_occlusion* p,size_t start,size_t count)
{
    const size_t index=p->node_count++;
    sandbox3d_authoring_occlusion_node* n=&p->nodes[index];
    const sandbox3d_authoring_occlusion_face* first=&p->faces[start];
    memcpy(n->lo,first->lo,sizeof(n->lo));
    memcpy(n->hi,first->hi,sizeof(n->hi));
    memcpy(n->normal_lo,first->normal_lo,sizeof(n->normal_lo));
    memcpy(n->normal_hi,first->normal_hi,sizeof(n->normal_hi));
    for(size_t j=1;j<count;++j)
        for(size_t k=0;k<3;++k)
        {
            const sandbox3d_authoring_occlusion_face* f=&p->faces[start+j];
            n->lo[k]=fminf(n->lo[k],f->lo[k]);n->hi[k]=fmaxf(n->hi[k],f->hi[k]);
            n->normal_lo[k]=fmin(n->normal_lo[k],f->normal_lo[k]);
            n->normal_hi[k]=fmax(n->normal_hi[k],f->normal_hi[k]);
        }
    n->start=start;n->count=count;
    /* Leaf size is a traversal performance choice, never a mesh capacity. */
    if(count<=8U) return;
    size_t axis=0;
    for(size_t k=1;k<3;++k)
        if((double)n->hi[k]-n->lo[k]>(double)n->hi[axis]-n->lo[axis]) axis=k;
    int (*compare)(const void*,const void*)=axis==0?sandbox3d_authoring_occlusion_compare_x:
        axis==1?sandbox3d_authoring_occlusion_compare_y:sandbox3d_authoring_occlusion_compare_z;
    qsort(p->faces+start,count,sizeof(*p->faces),compare);
    sandbox3d_authoring_occlusion_build(p,start,count/2U);
    n->right=p->node_count;
    sandbox3d_authoring_occlusion_build(p,start+count/2U,count-count/2U);
}

void sandbox3d_authoring_occlusion_destroy(sandbox3d_authoring_occlusion* p)
{
    if (!p) return;
    for (size_t i=0U; i<p->face_count; ++i)
        henka_free(p->faces[i].tessellation);
    henka_free(p->face_slots);
    henka_free(p->nodes);
    henka_free(p->faces);
    henka_free(p);
}

size_t sandbox3d_authoring_occlusion_bytes(const sandbox3d_authoring_occlusion* p)
{
    return p?p->bytes:0U;
}

henka_result sandbox3d_authoring_occlusion_prepare(const sandbox3d_authoring_object* object,
    sandbox3d_authoring_occlusion** out)
{
    if(!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if(!object||!object->mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(object->mesh);
    const size_t count=henka_authoring_mesh_get_counts(object->mesh).faces;
    size_t nodes=1U,face_bytes,node_bytes,total;
    /* Balanced leaf splitting stops at eight faces: every nonroot leaf has
     * at least four. Reserve at most two nodes per four faces plus root. */
    if(count>8U && !henka_checked_size_add(count/2U,1U,&nodes)) return HENKA_ERROR_OUT_OF_MEMORY;
    if(!henka_checked_size_multiply(count,sizeof(sandbox3d_authoring_occlusion_face),&face_bytes)||
       !henka_checked_size_multiply(nodes,sizeof(sandbox3d_authoring_occlusion_node),&node_bytes)||
       !henka_checked_size_add(face_bytes,node_bytes,&total)||
       !henka_checked_size_add(total,sizeof(sandbox3d_authoring_occlusion),&total)) return HENKA_ERROR_OUT_OF_MEMORY;
    sandbox3d_authoring_occlusion* p=henka_calloc(1U,sizeof(*p));
    if(!p) return HENKA_ERROR_OUT_OF_MEMORY;
    p->owner=object;p->mesh=object->mesh;p->revision=object->geometry_revision;p->bytes=total;
    if(henka_scene_get_entity_transform(object->scene,object->entity,&p->transform)!=HENKA_SUCCESS)
    {sandbox3d_authoring_occlusion_destroy(p);return HENKA_ERROR_INVALID_STATE;}
    if(count) p->faces=henka_calloc(count,sizeof(*p->faces));
    p->nodes=henka_calloc(nodes,sizeof(*p->nodes));
    if((count&&!p->faces)||!p->nodes){sandbox3d_authoring_occlusion_destroy(p);return HENKA_ERROR_OUT_OF_MEMORY;}
    for(size_t slot=0;slot<desc.max_faces;++slot)
    {
        henka_authoring_face_id id;
        const henka_authoring_face* face=henka_authoring_mesh_get_face_id_at(p->mesh,slot,&id)==HENKA_SUCCESS?
            henka_authoring_mesh_get_face(p->mesh,id):NULL;
        if(!face||!face->vertices||face->corner_count<3U||face->corner_count>desc.max_face_corners) continue;
        if(p->face_count>=count){sandbox3d_authoring_occlusion_destroy(p);return HENKA_ERROR_INVALID_STATE;}
        sandbox3d_authoring_occlusion_face* f=&p->faces[p->face_count];
        f->id=id;
        if(!henka_checked_size_to_u32(slot,&f->slot)){sandbox3d_authoring_occlusion_destroy(p);return HENKA_ERROR_INVALID_STATE;}
        for (size_t c=0U; c<face->corner_count; ++c)
        {
            const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(p->mesh,face->vertices[c]);
            if (!v)
            {
                sandbox3d_authoring_occlusion_destroy(p);
                return HENKA_SUCCESS; /* Let the reference scan validate it. */
            }
            const henka_vec3 w=sandbox3d_authoring_transform_point(p->transform,v->position);
            if (!sandbox3d_authoring_finite_vec3(w))
            {
                sandbox3d_authoring_occlusion_destroy(p);
                return HENKA_SUCCESS;
            }
            const float a[3]={w.x,w.y,w.z};
            for (size_t k=0U; k<3U; ++k)
            {
                f->lo[k]=c?fminf(f->lo[k],a[k]):a[k];
                f->hi[k]=c?fmaxf(f->hi[k],a[k]):a[k];
            }
        }
        const henka_result tessellation = henka_authoring_mesh_face_tessellation(
            p->mesh, id, &f->tessellation);
        if (tessellation != HENKA_SUCCESS)
        {
            sandbox3d_authoring_occlusion_destroy(p);
            return tessellation;
        }
        if (f->tessellation)
        {
            size_t extra;
            if (!henka_checked_size_multiply(face->corner_count-2U,
                    sizeof(*f->tessellation), &extra) ||
                !henka_checked_size_add(p->bytes, extra, &p->bytes))
            {
                henka_free(f->tessellation);
                sandbox3d_authoring_occlusion_destroy(p);
                return HENKA_ERROR_OUT_OF_MEMORY;
            }
        }
        /* Compute conservative bounds from the same triangles used by the
         * narrow phase. The alternative planar diagonals can change the
         * determinant conditioning even though the positions are unchanged. */
        for (size_t c=0U; c<face->corner_count-2U; ++c)
        {
            const henka_authoring_triangle_corners tri = henka_authoring_triangle_at(f->tessellation,c);
            henka_vec3 w[3];
            for (size_t i=0U; i<3U; ++i)
                w[i]=sandbox3d_authoring_transform_point(p->transform,henka_authoring_mesh_get_vertex(
                    p->mesh,face->vertices[tri.corner[i]])->position);
            const double u[3]={(double)w[1].x-w[0].x,(double)w[1].y-w[0].y,(double)w[1].z-w[0].z};
            const double v[3]={(double)w[2].x-w[0].x,(double)w[2].y-w[0].y,(double)w[2].z-w[0].z};
            const double scale=(fabs(u[0])+fabs(u[1])+fabs(u[2]))*(fabs(v[0])+fabs(v[1])+fabs(v[2]));
            const double cross[3]={u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
            size_t dominant=0;
            for (size_t k=1U; k<3U; ++k)
                if (fabs(cross[k])>fabs(cross[dominant])) dominant=k;
            const double sign=cross[dominant]<0?-1.:1.;
            for (size_t k=0U; k<3U; ++k)
            {
                /* Slivers and near-parallel determinants disable pruning. */
                const double q=scale>0?sign*cross[k]/scale:0.;
                f->normal_lo[k]=c?fmin(f->normal_lo[k],q):q;
                f->normal_hi[k]=c?fmax(f->normal_hi[k],q):q;
            }
        }
        ++p->face_count;
    }
    if(p->face_count) sandbox3d_authoring_occlusion_build(p,0,p->face_count);
    *out=p;
    return HENKA_SUCCESS;
}

static bool sandbox3d_authoring_occlusion_may_hit(const sandbox3d_authoring_occlusion_node* n,
    henka_ray ray,float maximum_distance)
{
    const double o[3]={ray.origin.x,ray.origin.y,ray.origin.z},d[3]={ray.direction.x,ray.direction.y,ray.direction.z};
    double det_lo=0,det_hi=0,near=0,far=maximum_distance;
    for(size_t k=0;k<3;++k)
    {
        const double a=d[k]*n->normal_lo[k],b=d[k]*n->normal_hi[k];
        det_lo+=fmin(a,b);det_hi+=fmax(a,b);
    }
    /* If any descendant triangle could have a poorly conditioned ray
     * determinant, do not broad-phase reject this node. The exact shared
     * triangle predicate remains the exclusive visibility authority. */
    if(det_lo<=0.0001 && det_hi>=-0.0001) return true;
    double scale=0.;
    for(size_t k=0;k<3;++k)
        scale+=fabs(o[k])+fabs(d[k])*maximum_distance+fmax(fabs(n->lo[k]),fabs(n->hi[k]));
    for(size_t k=0;k<3;++k)
    {
        /* Float input error margin is deliberately larger than accumulated
         * double solve error at the admitted determinant conditioning.
         * Expand both ends, including zero-thickness/boundary boxes. */
        const double pad=32.0*FLT_EPSILON*scale+DBL_MIN;
        const double lo=n->lo[k]-pad,hi=n->hi[k]+pad;
        if(d[k]==0.){if(o[k]<lo||o[k]>hi)return false;continue;}
        const double a=(lo-o[k])/d[k],b=(hi-o[k])/d[k];
        near=fmax(near,fmin(a,b));far=fmin(far,fmax(a,b));
        if(near>far)return false;
    }
    return true;
}

static bool sandbox3d_authoring_occlusion_query_node(const sandbox3d_authoring_occlusion* p,
    size_t index,henka_ray ray,float maximum_distance,const sandbox3d_authoring_face_ray_exclusion* exclusion)
{
    const sandbox3d_authoring_occlusion_node* n=&p->nodes[index];
    if(!sandbox3d_authoring_occlusion_may_hit(n,ray,maximum_distance)) return false;
    if(n->right) return sandbox3d_authoring_occlusion_query_node(p,index+1U,ray,maximum_distance,exclusion)||
        sandbox3d_authoring_occlusion_query_node(p,n->right,ray,maximum_distance,exclusion);
    for(size_t j=0;j<n->count;++j)
    {
        const sandbox3d_authoring_occlusion_face* cached=&p->faces[n->start+j];
        const henka_authoring_face* face=henka_authoring_mesh_get_face(p->mesh,cached->id);
        if(!face||sandbox3d_authoring_face_ray_excluded(face,exclusion)) continue;
        for(size_t c=0U;c<face->corner_count-2U;++c)
        {
            const henka_authoring_triangle_corners tri=henka_authoring_triangle_at(cached->tessellation,c);
            const henka_authoring_vertex* first=henka_authoring_mesh_get_vertex(p->mesh,face->vertices[tri.corner[0]]);
            const henka_authoring_vertex* second=henka_authoring_mesh_get_vertex(p->mesh,face->vertices[tri.corner[1]]);
            const henka_authoring_vertex* third=henka_authoring_mesh_get_vertex(p->mesh,face->vertices[tri.corner[2]]);
            if(first&&second&&third&&henka_ray_intersects_triangle(ray,
                sandbox3d_authoring_transform_point(p->transform,first->position),
                sandbox3d_authoring_transform_point(p->transform,second->position),
                sandbox3d_authoring_transform_point(p->transform,third->position),maximum_distance,NULL,NULL))
                return true;
        }
    }
    return false;
}

static void sandbox3d_authoring_occlusion_collect_slots(sandbox3d_authoring_occlusion* p,
    size_t index,henka_ray ray,float maximum_distance,size_t* count)
{
    const sandbox3d_authoring_occlusion_node* n=&p->nodes[index];
    if(!sandbox3d_authoring_occlusion_may_hit(n,ray,maximum_distance)) return;
    if(n->right)
    {
        sandbox3d_authoring_occlusion_collect_slots(p,index+1U,ray,maximum_distance,count);
        sandbox3d_authoring_occlusion_collect_slots(p,n->right,ray,maximum_distance,count);
    }
    else for(size_t j=0;j<n->count;++j) p->face_slots[(*count)++]=p->faces[n->start+j].slot;
}

static int sandbox3d_authoring_occlusion_compare_slots(const void* a,const void* b)
{
    const size_t first=*(const size_t*)a,second=*(const size_t*)b;
    return first<second?-1:first>second?1:0;
}

static henka_result sandbox3d_query_prepared_faces(
    const sandbox3d_authoring_object* object, sandbox3d_authoring_occlusion* prepared,
    henka_ray ray, henka_transform transform, float maximum_distance, uint32_t* out_component_id,
    float* out_distance, henka_vec2* uv, bool boundary)
{
    if (!prepared || !prepared->face_count)
        return sandbox3d_authoring_object_find_face_component(object->mesh, ray, transform,
            maximum_distance, out_component_id, out_distance, uv, boundary, NULL);
    if(!prepared->face_slots)
    {
        size_t bytes,total;
        if(!henka_checked_size_multiply(prepared->face_count,sizeof(*prepared->face_slots),&bytes)||
           !henka_checked_size_add(prepared->bytes,bytes,&total)) return HENKA_ERROR_OUT_OF_MEMORY;
        prepared->face_slots=henka_calloc(prepared->face_count,sizeof(*prepared->face_slots));
        if(!prepared->face_slots) return HENKA_ERROR_OUT_OF_MEMORY;
        prepared->bytes=total;
    }
    size_t count=0U;
    sandbox3d_authoring_occlusion_collect_slots(prepared,0U,ray,maximum_distance,&count);
    /* Preserve the original source slot order, including reused IDs, and
     * exact tessellation order. Rounded float nearest-depth updates have order-
     * sensitive ties: arbitrary tree ordering must never select another face.
     * The unfiltered boundary fallback remains the original reference scan. */
    if(count>1U) qsort(prepared->face_slots,count,sizeof(*prepared->face_slots),sandbox3d_authoring_occlusion_compare_slots);
    return sandbox3d_authoring_object_find_face_component_filtered(object->mesh,ray,transform,
        maximum_distance,out_component_id,out_distance,uv,boundary,NULL,prepared->face_slots,count,NULL,NULL);
}

henka_result sandbox3d_authoring_object_find_prepared_face_distance(
    const sandbox3d_authoring_object* object,sandbox3d_authoring_occlusion* prepared,
    henka_ray ray,float maximum_distance,uint32_t* out_component_id,float* out_distance)
{
    if(!out_component_id||!out_distance) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_component_id=HENKA_AUTHORING_INVALID_ID;
    if(!object||object->selection_mode!=SANDBOX3D_AUTHORING_SELECTION_FACE)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(!prepared)
        return sandbox3d_authoring_object_find_component_distance(object,ray,maximum_distance,out_component_id,out_distance);
    if(!isfinite(maximum_distance)||maximum_distance<=0||
        !sandbox3d_authoring_finite_vec3(ray.origin)||!sandbox3d_authoring_finite_vec3(ray.direction)||
        henka_vec3_length(ray.direction)<=0.000001f) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_transform transform;
    if(henka_scene_get_entity_transform(object->scene,object->entity,&transform)!=HENKA_SUCCESS||
        prepared->owner!=object||prepared->mesh!=object->mesh||
        prepared->revision!=object->geometry_revision||
        memcmp(&prepared->transform,&transform,sizeof(transform))!=0) return HENKA_ERROR_INVALID_STATE;
    if(!prepared->face_count)
        return sandbox3d_authoring_object_find_component_distance(object,ray,maximum_distance,out_component_id,out_distance);
    ray.direction=henka_vec3_normalize(ray.direction);
    return sandbox3d_query_prepared_faces(object, prepared, ray, transform,
        maximum_distance, out_component_id, out_distance, NULL, true);
}

henka_result sandbox3d_authoring_object_test_prepared_self_occlusion(
    const sandbox3d_authoring_object* object, const sandbox3d_authoring_occlusion* prepared, henka_ray ray,
    uint32_t component_id, float candidate_distance, bool* out_occluded)
{
    if (!out_occluded) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_occluded=true; /* No false-visible result on invalid inputs. */
    if (!object || !object->mesh || !isfinite(candidate_distance) || candidate_distance<0.0f ||
        !sandbox3d_authoring_finite_vec3(ray.origin) || !sandbox3d_authoring_finite_vec3(ray.direction) ||
        henka_vec3_length(ray.direction)<=0.000001f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_authoring_face_ray_exclusion exclusion={HENKA_AUTHORING_INVALID_ID,NULL};
    if (object->selection_mode==SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        if (!henka_authoring_mesh_get_face(object->mesh,component_id))
            return HENKA_ERROR_INVALID_ARGUMENT;
        *out_occluded=false; /* Face selection already resolves nearest surface. */
        return HENKA_SUCCESS;
    }
    if (object->selection_mode==SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        if (!henka_authoring_mesh_get_vertex(object->mesh,component_id))
            return HENKA_ERROR_INVALID_ARGUMENT;
        exclusion.vertex=component_id;
    }
    else if (object->selection_mode==SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        exclusion.edge=henka_authoring_mesh_get_edge(object->mesh,component_id);
        if (!exclusion.edge) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    else return HENKA_ERROR_INVALID_ARGUMENT;
    henka_transform transform;
    if (henka_scene_get_entity_transform(object->scene,object->entity,&transform)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_STATE;
    const float maximum_distance=candidate_distance-8.0f*FLT_EPSILON*candidate_distance;
    if (!(maximum_distance>0.0f))
    {
        *out_occluded=false;
        return HENKA_SUCCESS;
    }
    ray.direction=henka_vec3_normalize(ray.direction);
    if(prepared)
    {
        /* Snapshot validity is checked for every query; no stale source,
         * changed entity transform or geometry mutation can be reused. */
        if(prepared->owner!=object||prepared->mesh!=object->mesh||
           prepared->revision!=object->geometry_revision||
           memcmp(&prepared->transform,&transform,sizeof(transform))!=0)
            return HENKA_ERROR_INVALID_STATE;
        *out_occluded=prepared->face_count&&sandbox3d_authoring_occlusion_query_node(
            prepared,0U,ray,maximum_distance,&exclusion);
        return HENKA_SUCCESS;
    }
    uint32_t blocker=HENKA_AUTHORING_INVALID_ID;
    float distance;
    const henka_result result=sandbox3d_authoring_object_find_face_component(
        object->mesh,ray,transform,maximum_distance,&blocker,&distance,NULL,false,&exclusion);
    if (result==HENKA_ERROR_UNKNOWN)
    {
        *out_occluded=false;
        return HENKA_SUCCESS;
    }
    return result;
}

henka_result sandbox3d_authoring_object_test_self_occlusion(
    const sandbox3d_authoring_object* object,henka_ray ray,uint32_t component_id,
    float candidate_distance,bool* out_occluded)
{
    return sandbox3d_authoring_object_test_prepared_self_occlusion(object,NULL,ray,
        component_id,candidate_distance,out_occluded);
}

henka_result sandbox3d_authoring_object_find_component(
    const sandbox3d_authoring_object* object, henka_ray ray,
    float maximum_distance, uint32_t* out_component_id)
{
    return sandbox3d_authoring_object_find_component_distance(
        object, ray, maximum_distance, out_component_id, NULL);
}

henka_result sandbox3d_authoring_object_pick_component(
    sandbox3d_authoring_object* object,
    henka_ray ray,
    float maximum_distance,
    bool additive)
{
    uint32_t component_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = sandbox3d_authoring_object_find_component(
        object, ray, maximum_distance, &component_id);
    return result == HENKA_SUCCESS
        ? sandbox3d_authoring_object_select_component(object, component_id, additive)
        : result;
}

henka_result sandbox3d_authoring_object_move_selected_components(
    sandbox3d_authoring_object* object,
    henka_vec3 offset)
{
    henka_authoring_mesh* candidate = NULL;
    uint32_t* vertex_ids = NULL;
    size_t vertex_count = 0U;
    size_t selected_count;
    const uint32_t* selected_ids;
    size_t index;
    henka_result result;
    if (object == NULL || !sandbox3d_authoring_finite_vec3(offset)) return HENKA_ERROR_INVALID_ARGUMENT;
    result = sandbox3d_authoring_allocate_id_scratch(
        object->selected_vertex_slot_capacity, &vertex_ids);
    if (result != HENKA_SUCCESS) return result;
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        henka_free(vertex_ids);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        const henka_authoring_vertex_id* candidates = NULL;
        size_t candidate_count = 0U;
        if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        {
            candidates = &selected_ids[index]; candidate_count = 1U;
        }
        else if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(object->mesh, selected_ids[index]);
            if (edge != NULL) { candidates = edge->vertices; candidate_count = 2U; }
        }
        else
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(object->mesh, selected_ids[index]);
            if (face != NULL) { candidates = face->vertices; candidate_count = face->corner_count; }
        }
        for (size_t candidate_index = 0U; candidate_index < candidate_count; ++candidate_index)
        {
            size_t existing;
            bool duplicate = false;
            for (existing = 0U; existing < vertex_count; ++existing)
                if (vertex_ids[existing] == candidates[candidate_index]) duplicate = true;
            if (!duplicate && vertex_count < object->selected_vertex_slot_capacity)
                vertex_ids[vertex_count++] = candidates[candidate_index];
        }
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        for (index = 0U; index < vertex_count && result == HENKA_SUCCESS; ++index)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(candidate, vertex_ids[index]);
            result = vertex == NULL ? HENKA_ERROR_INVALID_ARGUMENT :
                henka_authoring_mesh_set_vertex_position(candidate, vertex->id, henka_vec3_add(vertex->position, offset));
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(object, candidate, true, object->selected_face);
    }
    if (result != HENKA_SUCCESS) henka_authoring_mesh_destroy(candidate);
    henka_free(vertex_ids);
    return result;
}

henka_result sandbox3d_authoring_object_apply_add_loose_vertex_candidate(
    henka_authoring_mesh* candidate,
    henka_vec3 position,
    henka_vec2 uv,
    uint32_t material_region,
    henka_authoring_vertex_id* out_vertex_id)
{
    if (out_vertex_id != NULL)
    {
        *out_vertex_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (candidate == NULL || out_vertex_id == NULL ||
        !sandbox3d_authoring_finite_vec3(position) ||
        !isfinite(uv.x) || !isfinite(uv.y))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_authoring_mesh_add_vertex(
        candidate, position, uv, material_region, out_vertex_id);
}

henka_result sandbox3d_authoring_object_add_loose_vertex(
    sandbox3d_authoring_object* object,
    henka_vec3 position,
    henka_vec2 uv,
    uint32_t material_region,
    henka_authoring_vertex_id* out_vertex_id)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_vertex_id vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;

    if (out_vertex_id != NULL)
    {
        *out_vertex_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (object == NULL || out_vertex_id == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_object_apply_add_loose_vertex_candidate(
            candidate, position, uv, material_region, &vertex_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
        return result;
    }
    *out_vertex_id = vertex_id;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_apply_add_loose_edge_candidate(
    henka_authoring_mesh* candidate,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    bool hard,
    henka_authoring_edge_id* out_edge_id)
{
    if (out_edge_id != NULL)
    {
        *out_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (candidate == NULL || out_edge_id == NULL ||
        first == HENKA_AUTHORING_INVALID_ID ||
        second == HENKA_AUTHORING_INVALID_ID || first == second)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_authoring_mesh_add_edge(
        candidate, first, second, hard, out_edge_id);
}

henka_result sandbox3d_authoring_object_add_loose_edge(
    sandbox3d_authoring_object* object,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    bool hard,
    henka_authoring_edge_id* out_edge_id)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;

    if (out_edge_id != NULL)
    {
        *out_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (object == NULL || out_edge_id == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_object_apply_add_loose_edge_candidate(
            candidate, first, second, hard, &edge_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
        return result;
    }
    *out_edge_id = edge_id;
    return HENKA_SUCCESS;
}

static bool sandbox3d_authoring_append_unique_id(
    uint32_t* ids,
    size_t* count,
    size_t capacity,
    uint32_t id)
{
    size_t index;

    if (ids == NULL || count == NULL || id == HENKA_AUTHORING_INVALID_ID)
    {
        return false;
    }
    for (index = 0U; index < *count; ++index)
    {
        if (ids[index] == id)
        {
            return true;
        }
    }
    if (*count >= capacity)
    {
        return false;
    }
    ids[(*count)++] = id;
    return true;
}

static henka_result sandbox3d_authoring_allocate_id_scratch(
    size_t capacity,
    uint32_t** out_ids)
{
    size_t bytes;
    if (out_ids == NULL || capacity == 0U ||
        !henka_checked_size_multiply(capacity, sizeof(uint32_t), &bytes))
    {
        if (out_ids != NULL) *out_ids = NULL;
        return HENKA_ERROR_LIMIT;
    }
    *out_ids = henka_calloc(capacity, sizeof(uint32_t));
    return *out_ids == NULL ? HENKA_ERROR_OUT_OF_MEMORY : HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_move_selected_face_normal(
    sandbox3d_authoring_object* object,
    float distance)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_vertex_id* vertex_ids;
    size_t vertex_count = 0U;
    size_t index;
    henka_vec3 normal;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (object == NULL || object->mesh == NULL || !isfinite(distance) ||
        fabsf(distance) > 100.0f ||
        object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
        object->selected_face == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (sandbox3d_authoring_object_face_loop(
            object, object->selected_face, &vertex_ids, &vertex_count) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_normal(
            object->mesh, object->selected_face, &normal) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        const henka_vec3 offset = henka_vec3_scale(normal, distance);
        for (index = 0U; index < vertex_count && result == HENKA_SUCCESS; ++index)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                candidate, vertex_ids[index]);
            result = vertex == NULL ? HENKA_ERROR_INVALID_ARGUMENT :
                henka_authoring_mesh_set_vertex_position(
                    candidate, vertex->id,
                    henka_vec3_add(vertex->position, offset));
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result == HENKA_SUCCESS)
        {
            candidate = NULL;
        }
    }

    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result sandbox3d_authoring_object_grow_component_selection(
    sandbox3d_authoring_object* object)
{
    uint32_t* additions = NULL;
    size_t addition_capacity;
    size_t addition_count = 0U;
    size_t selected_count = 0U;
    const uint32_t* selected_ids;
    size_t selected_index;

    if (object == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    addition_capacity = object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX
        ? object->selected_vertex_slot_capacity
        : object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE
            ? object->selected_edge_slot_capacity
            : object->selected_face_slot_capacity;
    if (sandbox3d_authoring_allocate_id_scratch(addition_capacity, &additions) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        for (selected_index = 0U; selected_index < selected_count; ++selected_index)
        {
            const size_t edge_count = henka_authoring_mesh_get_vertex_edge_count(
                object->mesh, (henka_authoring_vertex_id)selected_ids[selected_index]);
            size_t edge_index;
            for (edge_index = 0U; edge_index < edge_count; ++edge_index)
            {
                henka_authoring_edge_id edge_id;
                const henka_authoring_edge* edge;
                if (henka_authoring_mesh_get_vertex_edge_at(
                        object->mesh,
                        (henka_authoring_vertex_id)selected_ids[selected_index],
                        edge_index,
                        &edge_id) != HENKA_SUCCESS ||
                    (edge = henka_authoring_mesh_get_edge(object->mesh, edge_id)) == NULL)
                {
                    continue;
                }
                (void)sandbox3d_authoring_append_unique_id(
                    additions,
                    &addition_count,
                    addition_capacity,
                    edge->vertices[0] == selected_ids[selected_index]
                        ? edge->vertices[1]
                        : edge->vertices[0]);
            }
        }
    }
    else if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        for (selected_index = 0U; selected_index < selected_count; ++selected_index)
        {
            const henka_authoring_edge* selected_edge = henka_authoring_mesh_get_edge(
                object->mesh, (henka_authoring_edge_id)selected_ids[selected_index]);
            size_t endpoint_index;
            if (selected_edge == NULL)
            {
                continue;
            }
            for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
            {
                const size_t edge_count = henka_authoring_mesh_get_vertex_edge_count(
                    object->mesh, selected_edge->vertices[endpoint_index]);
                size_t edge_index;
                for (edge_index = 0U; edge_index < edge_count; ++edge_index)
                {
                    henka_authoring_edge_id edge_id;
                    if (henka_authoring_mesh_get_vertex_edge_at(
                            object->mesh,
                            selected_edge->vertices[endpoint_index],
                            edge_index,
                            &edge_id) == HENKA_SUCCESS)
                    {
                        (void)sandbox3d_authoring_append_unique_id(
                            additions,
                            &addition_count,
                            addition_capacity,
                            edge_id);
                    }
                }
            }
        }
    }
    else
    {
        for (selected_index = 0U; selected_index < selected_count; ++selected_index)
        {
            const henka_authoring_face* selected_face = henka_authoring_mesh_get_face(
                object->mesh, (henka_authoring_face_id)selected_ids[selected_index]);
            size_t corner;
            if (selected_face == NULL)
            {
                continue;
            }
            for (corner = 0U; corner < selected_face->corner_count; ++corner)
            {
                const henka_authoring_edge_id edge_id = selected_face->edges[corner];
                const size_t face_count = henka_authoring_mesh_get_edge_face_count(object->mesh, edge_id);
                size_t face_index;
                for (face_index = 0U; face_index < face_count; ++face_index)
                {
                    henka_authoring_face_id face_id;
                    if (henka_authoring_mesh_get_edge_face_at(
                            object->mesh, edge_id, face_index, &face_id) == HENKA_SUCCESS)
                    {
                        (void)sandbox3d_authoring_append_unique_id(
                            additions,
                            &addition_count,
                            addition_capacity,
                            face_id);
                    }
                }
            }
        }
    }

    {
        size_t write_index = 0U;
        for (selected_index = 0U; selected_index < addition_count; ++selected_index)
        {
            if (!sandbox3d_authoring_component_selected(object, additions[selected_index]))
            {
                additions[write_index++] = additions[selected_index];
            }
        }
        addition_count = write_index;
    }
    for (selected_index = 0U; selected_index < addition_count; ++selected_index)
    {
        henka_result result = sandbox3d_authoring_object_select_component(
            object, additions[selected_index], true);
        if (result != HENKA_SUCCESS)
        {
            henka_free(additions);
            return result;
        }
    }
    henka_free(additions);
    return HENKA_SUCCESS;
}

static int sandbox3d_authoring_compare_ids(const void* left, const void* right)
{
    const uint32_t first = *(const uint32_t*)left;
    const uint32_t second = *(const uint32_t*)right;
    return first < second ? -1 : first > second ? 1 : 0;
}

static bool sandbox3d_authoring_selection_face_normal(
    const henka_authoring_mesh* mesh, henka_authoring_face_id face_id, henka_vec3* out_normal)
{
    return henka_authoring_mesh_get_face_normal(mesh, face_id, out_normal) == HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_select_matching_components(
    sandbox3d_authoring_object* object,
    const sandbox3d_authoring_selection_query* query)
{
    henka_authoring_mesh_desc desc;
    uint32_t* matching_ids = NULL;
    size_t slot_capacity;
    size_t matching_count = 0U;
    size_t slot;
    uint32_t active_id;
    uint32_t material_region = 0U;
    henka_vec3 reference_normal = {0.0f, 0.0f, 0.0f};
    bool requires_active = false;
    henka_result result;

    if (object == NULL || query == NULL || object->mesh == NULL ||
        query->kind < SANDBOX3D_AUTHORING_SELECTION_QUERY_BOUNDARY ||
        query->kind > SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_MATERIAL_REGION)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(object->mesh);
    if (query->kind <= SANDBOX3D_AUTHORING_SELECTION_QUERY_HARD_EDGE &&
        object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if ((query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_FACE_SIDE_COUNT ||
         query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_NORMAL) &&
        object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if ((query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_MATERIAL_REGION ||
         query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_MATERIAL_REGION) &&
        object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_FACE_SIDE_COUNT &&
        (query->face_side_count < 3U || query->face_side_count > desc.max_face_corners))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_NORMAL &&
        (!isfinite(query->minimum_normal_dot) ||
         query->minimum_normal_dot < -1.0f || query->minimum_normal_dot > 1.0f))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    active_id = object->active_component_id;
    requires_active =
        query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_NORMAL ||
        query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_MATERIAL_REGION;
    if (requires_active && !sandbox3d_authoring_current_component_active(object, active_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_NORMAL &&
        !sandbox3d_authoring_selection_face_normal(
            object->mesh, (henka_authoring_face_id)active_id, &reference_normal))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_MATERIAL_REGION)
    {
        if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                object->mesh, (henka_authoring_vertex_id)active_id);
        if (vertex == NULL) {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
            material_region = vertex->material_region;
        }
        else
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                object->mesh, (henka_authoring_face_id)active_id);
        if (face == NULL) {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
            material_region = face->material_region;
        }
    }
    else
    {
        material_region = query->material_region;
    }

    slot_capacity = object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX
        ? desc.max_vertices
        : object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE
            ? desc.max_edges
            : desc.max_faces;
    if (slot_capacity == 0U)
    {
        return HENKA_ERROR_LIMIT;
    }
    result = sandbox3d_authoring_allocate_id_scratch(
        slot_capacity, &matching_ids);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    for (slot = 0U; slot < slot_capacity; ++slot)
    {
        uint32_t id = HENKA_AUTHORING_INVALID_ID;
        bool matches = false;
        const henka_result id_result =
            object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX
            ? henka_authoring_mesh_get_vertex_id_at(object->mesh, slot, &id)
            : object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE
                ? henka_authoring_mesh_get_edge_id_at(object->mesh, slot, &id)
                : henka_authoring_mesh_get_face_id_at(object->mesh, slot, &id);
        if (id_result != HENKA_SUCCESS)
        {
            continue;
        }
        if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                object->mesh, (henka_authoring_edge_id)id);
            matches = edge != NULL &&
                ((query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_BOUNDARY &&
                  edge->face_count == 1U) ||
                 (query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_HARD_EDGE &&
                  edge->hard));
        }
        else if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                object->mesh, (henka_authoring_vertex_id)id);
            matches = vertex != NULL && vertex->material_region == material_region;
        }
        else
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                object->mesh, (henka_authoring_face_id)id);
            if (face != NULL &&
                (query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_MATERIAL_REGION ||
                 query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_MATERIAL_REGION))
            {
                matches = face->material_region == material_region;
            }
            else if (face != NULL &&
                query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_FACE_SIDE_COUNT)
            {
                matches = face->corner_count == query->face_side_count;
            }
            else if (face != NULL &&
                query->kind == SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_NORMAL)
            {
                henka_vec3 normal;
                matches = sandbox3d_authoring_selection_face_normal(
                    object->mesh, face->id, &normal) &&
                    henka_vec3_dot(reference_normal, normal) >= query->minimum_normal_dot;
            }
        }
        if (matches)
        {
            matching_ids[matching_count++] = id;
        }
    }
    qsort(matching_ids, matching_count, sizeof(*matching_ids),
        sandbox3d_authoring_compare_ids);
    if (matching_count == 0U)
    {
        active_id = HENKA_AUTHORING_INVALID_ID;
    }
    else if (!sandbox3d_authoring_component_selected(object, active_id) ||
        !bsearch(&active_id, matching_ids, matching_count, sizeof(*matching_ids),
            sandbox3d_authoring_compare_ids))
    {
        active_id = matching_ids[0];
    }
    result = sandbox3d_authoring_replace_current_selection(
        object, matching_ids, matching_count, active_id);
    henka_free(matching_ids);
    return result;
}

static henka_result sandbox3d_authoring_replace_edge_selection(
    sandbox3d_authoring_object* object,
    const uint32_t* edge_ids,
    size_t edge_count,
    henka_authoring_edge_id active_id)
{
    uint32_t* sorted_ids = NULL;
    size_t edge_index;
    size_t bytes;
    bool active_present = false;
    henka_result result;

    if (object == NULL || object->mesh == NULL || edge_ids == NULL ||
        edge_count == 0U || active_id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (edge_count > object->selected_edge_slot_capacity ||
        !henka_checked_size_multiply(edge_count, sizeof(*sorted_ids), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    sorted_ids = henka_malloc(bytes);
    if (sorted_ids == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memcpy(sorted_ids, edge_ids, bytes);
    qsort(sorted_ids, edge_count, sizeof(*sorted_ids),
        sandbox3d_authoring_compare_ids);
    for (edge_index = 0U; edge_index < edge_count; ++edge_index)
    {
        const henka_authoring_edge_id edge_id = sorted_ids[edge_index];
        if (edge_id == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_get_edge(object->mesh, edge_id) == NULL ||
            (edge_index > 0U && sorted_ids[edge_index - 1U] == edge_id))
        {
            henka_free(sorted_ids);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (edge_id == active_id)
        {
            active_present = true;
        }
    }
    if (!active_present)
    {
        henka_free(sorted_ids);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_replace_current_selection(
        object, sorted_ids, edge_count, active_id);
    henka_free(sorted_ids);
    return result;
}

static henka_result sandbox3d_authoring_collect_edge_loop_branch(
    const sandbox3d_authoring_object* object,
    henka_authoring_edge_id current_edge_id,
    henka_authoring_vertex_id current_vertex_id,
    uint32_t* loop_edges,
    size_t* edge_count,
    size_t edge_capacity)
{
    size_t step;
    if (object == NULL || loop_edges == NULL || edge_count == NULL ||
        edge_capacity == 0U || current_vertex_id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (step = 0U; step < edge_capacity; ++step)
    {
        const henka_authoring_edge* current_edge = henka_authoring_mesh_get_edge(
            object->mesh, current_edge_id);
        const size_t face_count = henka_authoring_mesh_get_edge_face_count(
            object->mesh, current_edge_id);
        henka_authoring_edge_id side_edges[2];
        size_t side_count = 0U;
        size_t face_index;
        size_t incident_count;
        size_t incident_index;
        henka_authoring_edge_id next_edge_id = HENKA_AUTHORING_INVALID_ID;
        size_t next_count = 0U;

        if (current_edge == NULL || face_count == 0U || face_count > 2U ||
            henka_authoring_mesh_get_vertex(object->mesh, current_vertex_id) == NULL)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        for (face_index = 0U; face_index < face_count; ++face_index)
        {
            henka_authoring_face_id face_id;
            const henka_authoring_face* face;
            size_t current_corner = 0U;
            size_t edge_occurrences = 0U;
            if (henka_authoring_mesh_get_edge_face_at(
                    object->mesh, current_edge_id, face_index, &face_id) != HENKA_SUCCESS)
            {
                return HENKA_ERROR_UNKNOWN;
            }
            face = henka_authoring_mesh_get_face(object->mesh, face_id);
            if (face == NULL)
            {
                return HENKA_ERROR_UNKNOWN;
            }
            if (face->corner_count != 4U || face->vertices == NULL || face->edges == NULL)
            {
                return HENKA_SUCCESS;
            }
            for (current_corner = 0U;
                 current_corner < face->corner_count;
                 ++current_corner)
            {
                if (face->edges[current_corner] == current_edge_id)
                {
                    ++edge_occurrences;
                }
            }
            if (edge_occurrences != 1U)
            {
                return HENKA_ERROR_UNKNOWN;
            }
            for (current_corner = 0U;
                 current_corner < face->corner_count;
                 ++current_corner)
            {
                if (face->edges[current_corner] == current_edge_id)
                {
                    break;
                }
            }
            if (face->vertices[current_corner] == current_vertex_id)
            {
                side_edges[side_count++] = face->edges[
                    (current_corner + face->corner_count - 1U) % face->corner_count];
            }
            else if (face->vertices[(current_corner + 1U) % face->corner_count] == current_vertex_id)
            {
                side_edges[side_count++] = face->edges[(current_corner + 1U) % face->corner_count];
            }
            else
            {
                return HENKA_ERROR_UNKNOWN;
            }
        }
        incident_count = henka_authoring_mesh_get_vertex_edge_count(
            object->mesh, current_vertex_id);
        for (incident_index = 0U; incident_index < incident_count; ++incident_index)
        {
            henka_authoring_edge_id candidate_id;
            bool is_side_edge = false;
            size_t side_index;
            if (henka_authoring_mesh_get_vertex_edge_at(
                    object->mesh,
                    current_vertex_id,
                    incident_index,
                    &candidate_id) != HENKA_SUCCESS)
            {
                return HENKA_ERROR_UNKNOWN;
            }
            if (candidate_id == current_edge_id)
            {
                continue;
            }
            for (side_index = 0U; side_index < side_count; ++side_index)
            {
                if (side_edges[side_index] == candidate_id)
                {
                    is_side_edge = true;
                    break;
                }
            }
            if (!is_side_edge)
            {
                next_edge_id = candidate_id;
                ++next_count;
            }
        }
        if (next_count == 0U || next_count > 1U)
        {
            return HENKA_SUCCESS;
        }
        if (henka_authoring_mesh_get_edge(object->mesh, next_edge_id) == NULL)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        for (incident_index = 0U; incident_index < *edge_count; ++incident_index)
        {
            if (loop_edges[incident_index] == next_edge_id)
            {
                return HENKA_SUCCESS;
            }
        }
        if (!sandbox3d_authoring_append_unique_id(
                loop_edges, edge_count, edge_capacity, next_edge_id))
        {
            return HENKA_ERROR_LIMIT;
        }
        {
            const henka_authoring_edge* next_edge = henka_authoring_mesh_get_edge(
                object->mesh, next_edge_id);
            if (next_edge->vertices[0] == current_vertex_id)
            {
                current_vertex_id = next_edge->vertices[1];
            }
            else if (next_edge->vertices[1] == current_vertex_id)
            {
                current_vertex_id = next_edge->vertices[0];
            }
            else
            {
                return HENKA_ERROR_UNKNOWN;
            }
        }
        current_edge_id = next_edge_id;
    }
    return HENKA_ERROR_LIMIT;
}

henka_result sandbox3d_authoring_object_select_edge_loop(
    sandbox3d_authoring_object* object)
{
    uint32_t* loop_edges = NULL;
    const size_t loop_capacity = object != NULL ? object->selected_edge_slot_capacity : 0U;
    const henka_authoring_edge* active_edge;
    const henka_authoring_edge_id active_id = object != NULL
        ? object->active_component_id : HENKA_AUTHORING_INVALID_ID;
    size_t edge_count = 0U;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE ||
        !henka_authoring_mesh_validate(object->mesh) || loop_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    active_edge = henka_authoring_mesh_get_edge(object->mesh, active_id);
    if (active_edge == NULL || active_edge->face_count == 0U || active_edge->face_count > 2U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_allocate_id_scratch(loop_capacity, &loop_edges);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (!sandbox3d_authoring_append_unique_id(
            loop_edges, &edge_count, loop_capacity, active_id))
    {
        henka_free(loop_edges);
        return HENKA_ERROR_LIMIT;
    }
    result = sandbox3d_authoring_collect_edge_loop_branch(
        object, active_id, active_edge->vertices[0], loop_edges, &edge_count, loop_capacity);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_collect_edge_loop_branch(
            object, active_id, active_edge->vertices[1], loop_edges, &edge_count, loop_capacity);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_replace_edge_selection(object, loop_edges, edge_count, active_id);
    }
    henka_free(loop_edges);
    return result;
}

static henka_result sandbox3d_authoring_collect_edge_ring_branch(
    const sandbox3d_authoring_object* object,
    henka_authoring_face_id current_face_id,
    henka_authoring_edge_id current_edge_id,
    uint32_t* ring_edges,
    size_t* edge_count,
    size_t edge_capacity)
{
    size_t step;
    if (object == NULL || ring_edges == NULL || edge_count == NULL || edge_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (step = 0U; step < edge_capacity; ++step)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            object->mesh, current_face_id);
        henka_authoring_edge_id opposite_edge_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_face_id next_face_id = HENKA_AUTHORING_INVALID_ID;
        size_t current_corner = 0U;
        size_t edge_occurrences = 0U;
        size_t face_index;
        size_t opposite_face_count;

        if (face == NULL)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        if (face->corner_count != 4U || face->edges == NULL)
        {
            return HENKA_SUCCESS;
        }
        for (current_corner = 0U;
             current_corner < face->corner_count;
             ++current_corner)
        {
            if (face->edges[current_corner] == current_edge_id)
            {
                ++edge_occurrences;
            }
        }
        if (edge_occurrences != 1U)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        for (current_corner = 0U;
             current_corner < face->corner_count;
             ++current_corner)
        {
            if (face->edges[current_corner] == current_edge_id)
            {
                opposite_edge_id = face->edges[(current_corner + 2U) % 4U];
                break;
            }
        }
        if (opposite_edge_id == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_get_edge(object->mesh, opposite_edge_id) == NULL)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        for (face_index = 0U; face_index < *edge_count; ++face_index)
        {
            if (ring_edges[face_index] == opposite_edge_id)
            {
                return HENKA_SUCCESS;
            }
        }
        if (!sandbox3d_authoring_append_unique_id(
                ring_edges, edge_count, edge_capacity, opposite_edge_id))
        {
            return HENKA_ERROR_LIMIT;
        }
        opposite_face_count = henka_authoring_mesh_get_edge_face_count(
            object->mesh, opposite_edge_id);
        if (opposite_face_count > 2U || opposite_face_count == 0U)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        if (opposite_face_count == 1U)
        {
            return HENKA_SUCCESS;
        }
        for (face_index = 0U; face_index < opposite_face_count; ++face_index)
        {
            henka_authoring_face_id candidate_face_id;
            if (henka_authoring_mesh_get_edge_face_at(
                    object->mesh,
                    opposite_edge_id,
                    face_index,
                    &candidate_face_id) != HENKA_SUCCESS)
            {
                return HENKA_ERROR_UNKNOWN;
            }
            if (candidate_face_id != current_face_id)
            {
                next_face_id = candidate_face_id;
                break;
            }
        }
        if (next_face_id == HENKA_AUTHORING_INVALID_ID)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        current_edge_id = opposite_edge_id;
        current_face_id = next_face_id;
    }
    return HENKA_ERROR_LIMIT;
}

henka_result sandbox3d_authoring_object_select_edge_ring(
    sandbox3d_authoring_object* object)
{
    uint32_t* ring_edges = NULL;
    const size_t ring_capacity = object != NULL ? object->selected_edge_slot_capacity : 0U;
    const henka_authoring_edge* active_edge;
    const henka_authoring_edge_id active_id = object != NULL
        ? object->active_component_id : HENKA_AUTHORING_INVALID_ID;
    size_t adjacent_face_index;
    size_t adjacent_face_count;
    size_t edge_count = 0U;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE ||
        !henka_authoring_mesh_validate(object->mesh) || ring_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    active_edge = henka_authoring_mesh_get_edge(object->mesh, active_id);
    if (active_edge == NULL || active_edge->face_count == 0U || active_edge->face_count > 2U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_allocate_id_scratch(ring_capacity, &ring_edges);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (!sandbox3d_authoring_append_unique_id(
            ring_edges, &edge_count, ring_capacity, active_id))
    {
        henka_free(ring_edges);
        return HENKA_ERROR_LIMIT;
    }
    adjacent_face_count = active_edge->face_count;
    for (adjacent_face_index = 0U;
         adjacent_face_index < adjacent_face_count && result == HENKA_SUCCESS;
         ++adjacent_face_index)
    {
        henka_authoring_face_id face_id;
        if (henka_authoring_mesh_get_edge_face_at(
                object->mesh, active_id, adjacent_face_index, &face_id) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_UNKNOWN;
            break;
        }
        result = sandbox3d_authoring_collect_edge_ring_branch(
            object, face_id, active_id, ring_edges, &edge_count, ring_capacity);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_replace_edge_selection(object, ring_edges, edge_count, active_id);
    }
    henka_free(ring_edges);
    return result;
}

henka_result sandbox3d_authoring_object_dissolve_selected_edge(
    sandbox3d_authoring_object* object)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = selected_count == 1U
            ? henka_authoring_mesh_dissolve_edge(
                  candidate, (henka_authoring_edge_id)selected_ids[0], &report)
            : henka_authoring_mesh_dissolve_edges(
                  candidate,
                  (const henka_authoring_edge_id*)selected_ids,
                  selected_count,
                  &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_flip_selected_edge(
    sandbox3d_authoring_object* object)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    sandbox3d_authoring_component_selection_snapshot after_snapshot = {0};
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    bool published = false;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count != 1U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    {
        const henka_authoring_edge* selected_edge = henka_authoring_mesh_get_edge(
            object->mesh, (henka_authoring_edge_id)selected_ids[0]);
        if (selected_edge == NULL || selected_edge->face_count != 2U ||
            selected_edge->hard || selected_edge->seam)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    result = sandbox3d_authoring_capture_component_selection_history_slot(
        object, object->selection_history_cursor);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_flip_edge(
            candidate, (henka_authoring_edge_id)selected_ids[0], &new_edge_id, &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_selection_reserve_ids(
            &object->selected_edges,
            &object->selected_edge_capacity,
            1U,
            object->selected_edge_slot_capacity);
    }
    if (result == HENKA_SUCCESS)
    {
        after_snapshot.ids = henka_malloc(sizeof(*after_snapshot.ids));
        if (after_snapshot.ids == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
        }
        else
        {
            after_snapshot.mode = SANDBOX3D_AUTHORING_SELECTION_EDGE;
            after_snapshot.active_component_id = new_edge_id;
            after_snapshot.ids[0] = new_edge_id;
            after_snapshot.count = 1U;
            after_snapshot.valid = true;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
        published = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_replace_current_selection(
            object, after_snapshot.ids, 1U, new_edge_id);
        if (result == HENKA_SUCCESS)
        {
            sandbox3d_authoring_destroy_component_selection_snapshot(
                &object->component_selection_history[object->selection_history_cursor]);
            object->component_selection_history[object->selection_history_cursor] = after_snapshot;
            after_snapshot.ids = NULL;
        }
    }
    if (result != HENKA_SUCCESS && !published)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    sandbox3d_authoring_destroy_component_selection_snapshot(&after_snapshot);
    return result;
}

henka_result sandbox3d_authoring_object_split_selected_loose_edge(
    sandbox3d_authoring_object* object)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    size_t replacement_count;
    size_t index;
    henka_authoring_edge_id* edge_ids = NULL;
    henka_authoring_vertex_id* split_vertex_ids = NULL;
    henka_authoring_edge_id* first_edge_ids = NULL;
    henka_authoring_edge_id* second_edge_ids = NULL;
    uint32_t* replacement_ids = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    sandbox3d_authoring_component_selection_snapshot after_snapshot = {0};
    bool published = false;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U ||
        selected_count > SIZE_MAX / 2U ||
        selected_count > SIZE_MAX / sizeof(*edge_ids))
    {
        return selected_ids == NULL || selected_count == 0U
            ? HENKA_ERROR_INVALID_ARGUMENT
            : HENKA_ERROR_LIMIT;
    }
    replacement_count = selected_count * 2U;
    if (replacement_count > SIZE_MAX / sizeof(*replacement_ids))
    {
        return HENKA_ERROR_LIMIT;
    }
    edge_ids = henka_malloc(selected_count * sizeof(*edge_ids));
    split_vertex_ids = henka_malloc(selected_count * sizeof(*split_vertex_ids));
    first_edge_ids = henka_malloc(selected_count * sizeof(*first_edge_ids));
    second_edge_ids = henka_malloc(selected_count * sizeof(*second_edge_ids));
    replacement_ids = henka_malloc(replacement_count * sizeof(*replacement_ids));
    if (edge_ids == NULL || split_vertex_ids == NULL || first_edge_ids == NULL ||
        second_edge_ids == NULL || replacement_ids == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        edge_ids[index] = (henka_authoring_edge_id)selected_ids[index];
    }
    result = sandbox3d_authoring_capture_component_selection_history_slot(
        object, object->selection_history_cursor);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_split_loose_edges(
            candidate, edge_ids, selected_count, split_vertex_ids,
            first_edge_ids, second_edge_ids, &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_selection_reserve_ids(
            &object->selected_edges,
            &object->selected_edge_capacity,
            replacement_count,
            object->selected_edge_slot_capacity);
    }
    if (result == HENKA_SUCCESS)
    {
        after_snapshot.ids = henka_malloc(replacement_count * sizeof(*after_snapshot.ids));
        if (after_snapshot.ids == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
        }
        else
        {
            after_snapshot.mode = SANDBOX3D_AUTHORING_SELECTION_EDGE;
            after_snapshot.active_component_id = first_edge_ids[0U];
            after_snapshot.count = replacement_count;
            for (index = 0U; index < selected_count; ++index)
            {
                after_snapshot.ids[index * 2U] = first_edge_ids[index];
                after_snapshot.ids[index * 2U + 1U] = second_edge_ids[index];
            }
            after_snapshot.valid = true;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
        published = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        for (index = 0U; index < selected_count; ++index)
        {
            replacement_ids[index * 2U] = first_edge_ids[index];
            replacement_ids[index * 2U + 1U] = second_edge_ids[index];
        }
        result = sandbox3d_authoring_replace_current_selection(
            object, replacement_ids, replacement_count, first_edge_ids[0U]);
        if (result == HENKA_SUCCESS)
        {
            sandbox3d_authoring_destroy_component_selection_snapshot(
                &object->component_selection_history[object->selection_history_cursor]);
            object->component_selection_history[object->selection_history_cursor] =
                after_snapshot;
            after_snapshot.ids = NULL;
        }
    }
    if (result != HENKA_SUCCESS && !published)
    {
        henka_authoring_mesh_destroy(candidate);
    }
cleanup:
    sandbox3d_authoring_destroy_component_selection_snapshot(&after_snapshot);
    henka_free(replacement_ids);
    henka_free(second_edge_ids);
    henka_free(first_edge_ids);
    henka_free(split_vertex_ids);
    henka_free(edge_ids);
    return result;
}

henka_result sandbox3d_authoring_object_split_selected_edge(
    sandbox3d_authoring_object* object,
    float factor)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    size_t replacement_count;
    size_t index;
    henka_authoring_edge_id* edge_ids = NULL;
    henka_authoring_vertex_id* split_vertex_ids = NULL;
    henka_authoring_edge_id* first_edge_ids = NULL;
    henka_authoring_edge_id* second_edge_ids = NULL;
    uint32_t* replacement_ids = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    sandbox3d_authoring_component_selection_snapshot after_snapshot = {0};
    bool published = false;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE ||
        !isfinite(factor) || factor <= 0.0f || factor >= 1.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (selected_count > SIZE_MAX / 2U || selected_count > SIZE_MAX / sizeof(*edge_ids))
    {
        return HENKA_ERROR_LIMIT;
    }
    replacement_count = selected_count * 2U;
    if (replacement_count > SIZE_MAX / sizeof(*replacement_ids))
    {
        return HENKA_ERROR_LIMIT;
    }
    edge_ids = henka_malloc(selected_count * sizeof(*edge_ids));
    split_vertex_ids = henka_malloc(selected_count * sizeof(*split_vertex_ids));
    first_edge_ids = henka_malloc(selected_count * sizeof(*first_edge_ids));
    second_edge_ids = henka_malloc(selected_count * sizeof(*second_edge_ids));
    replacement_ids = henka_malloc(replacement_count * sizeof(*replacement_ids));
    if (edge_ids == NULL || split_vertex_ids == NULL || first_edge_ids == NULL ||
        second_edge_ids == NULL || replacement_ids == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        edge_ids[index] = (henka_authoring_edge_id)selected_ids[index];
    }
    result = sandbox3d_authoring_capture_component_selection_history_slot(
        object, object->selection_history_cursor);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        const henka_result chain_batch_result =
            henka_authoring_mesh_split_boundary_edge_chains(
                candidate, edge_ids, selected_count, factor, split_vertex_ids,
                first_edge_ids, second_edge_ids, &report);
        if (chain_batch_result == HENKA_SUCCESS)
        {
            result = HENKA_SUCCESS;
        }
        else if (chain_batch_result == HENKA_ERROR_INVALID_ARGUMENT ||
                 chain_batch_result == HENKA_ERROR_LIMIT)
        {
            const henka_result chain_result =
                henka_authoring_mesh_split_boundary_edge_chain(
                    candidate, edge_ids, selected_count, factor,
                    split_vertex_ids, first_edge_ids, second_edge_ids, &report);
            if (chain_result == HENKA_SUCCESS)
            {
                result = HENKA_SUCCESS;
            }
            else if (chain_result == HENKA_ERROR_INVALID_ARGUMENT ||
                     chain_result == HENKA_ERROR_LIMIT)
            {
                result = henka_authoring_mesh_split_edges(
                    candidate, edge_ids, selected_count, factor,
                    split_vertex_ids, first_edge_ids, second_edge_ids, &report);
                if (result == HENKA_ERROR_INVALID_ARGUMENT &&
                    chain_batch_result == HENKA_ERROR_LIMIT)
                {
                    result = chain_batch_result;
                }
            }
            else
            {
                result = chain_result;
            }
        }
        else
        {
            result = chain_batch_result;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_selection_reserve_ids(
            &object->selected_edges,
            &object->selected_edge_capacity,
            replacement_count,
            object->selected_edge_slot_capacity);
    }
    if (result == HENKA_SUCCESS)
    {
        after_snapshot.ids = henka_malloc(replacement_count * sizeof(*after_snapshot.ids));
        if (after_snapshot.ids == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
        }
        else
        {
            after_snapshot.mode = SANDBOX3D_AUTHORING_SELECTION_EDGE;
            after_snapshot.active_component_id = first_edge_ids[0U];
            after_snapshot.count = replacement_count;
            for (index = 0U; index < selected_count; ++index)
            {
                replacement_ids[index * 2U] = first_edge_ids[index];
                replacement_ids[index * 2U + 1U] = second_edge_ids[index];
                after_snapshot.ids[index * 2U] = first_edge_ids[index];
                after_snapshot.ids[index * 2U + 1U] = second_edge_ids[index];
            }
            after_snapshot.valid = true;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
        published = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_replace_current_selection(
            object, replacement_ids, replacement_count, replacement_ids[0U]);
        if (result == HENKA_SUCCESS)
        {
            sandbox3d_authoring_destroy_component_selection_snapshot(
                &object->component_selection_history[object->selection_history_cursor]);
            object->component_selection_history[object->selection_history_cursor] =
                after_snapshot;
            after_snapshot.ids = NULL;
        }
    }
cleanup:
    if (result != HENKA_SUCCESS && !published)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    sandbox3d_authoring_destroy_component_selection_snapshot(&after_snapshot);
    henka_free(edge_ids);
    henka_free(split_vertex_ids);
    henka_free(first_edge_ids);
    henka_free(second_edge_ids);
    henka_free(replacement_ids);
    return result;
}

henka_result sandbox3d_authoring_object_build_selected_boundary_bridge_candidate(
    const sandbox3d_authoring_object* object,
    henka_authoring_mesh** out_candidate,
    henka_authoring_face_id* out_bridge_face_id,
    henka_authoring_modeling_report* out_report)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_edge_id* edge_ids = NULL;
    henka_authoring_face_id* bridge_face_ids = NULL;
    size_t bridge_face_count = 0U;
    henka_authoring_face_id bridge_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_result result;

    if (out_candidate != NULL)
    {
        *out_candidate = NULL;
    }
    if (out_bridge_face_id != NULL)
    {
        *out_bridge_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_report != NULL)
    {
        *out_report = (henka_authoring_modeling_report){0};
    }
    if (object == NULL || out_candidate == NULL || out_bridge_face_id == NULL ||
        object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count < 2U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (selected_count == 2U)
    {
        result = henka_authoring_mesh_clone(object->mesh, &candidate);
    }
    else if ((selected_count & 1U) != 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    else
    {
        size_t selected_index;
        edge_ids = (henka_authoring_edge_id*)henka_malloc(
            selected_count * sizeof(*edge_ids));
        bridge_face_ids = (henka_authoring_face_id*)henka_malloc(
            (selected_count / 2U) * sizeof(*bridge_face_ids));
        if (edge_ids == NULL || bridge_face_ids == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto cleanup;
        }
        for (selected_index = 0U; selected_index < selected_count; ++selected_index)
        {
            edge_ids[selected_index] = (henka_authoring_edge_id)selected_ids[selected_index];
        }
        result = henka_authoring_mesh_clone(object->mesh, &candidate);
    }
    if (result == HENKA_SUCCESS)
    {
        if (selected_count == 2U)
        {
            result = henka_authoring_mesh_bridge_boundary_edges(
                candidate,
                (henka_authoring_edge_id)selected_ids[0],
                (henka_authoring_edge_id)selected_ids[1],
                &bridge_face_id,
                &report);
        }
        else
        {
            result = henka_authoring_mesh_bridge_boundary_edge_chain_pairs(
                candidate, edge_ids, selected_count, bridge_face_ids,
                selected_count / 2U, &bridge_face_count, &report);
            if (result == HENKA_SUCCESS && bridge_face_count > 0U)
            {
                bridge_face_id = bridge_face_ids[0];
            }
        }
    }
    if (result == HENKA_SUCCESS)
    {
        *out_candidate = candidate;
        *out_bridge_face_id = bridge_face_id;
        if (out_report != NULL)
        {
            *out_report = report;
        }
        candidate = NULL;
    }
cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(edge_ids);
    henka_free(bridge_face_ids);
    return result;
}

henka_result sandbox3d_authoring_object_bridge_selected_boundary_edges(
    sandbox3d_authoring_object* object)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id bridge_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_result result =
        sandbox3d_authoring_object_build_selected_boundary_bridge_candidate(
            object, &candidate, &bridge_face_id, &report);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, bridge_face_id);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_fill_selected_boundary_loop(
    sandbox3d_authoring_object* object)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id* filled_face_ids = NULL;
    size_t filled_face_count = 0U;
    henka_authoring_modeling_report report = {0};
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count < 3U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (selected_count > SIZE_MAX / sizeof(*filled_face_ids))
    {
        return HENKA_ERROR_LIMIT;
    }
    filled_face_ids = henka_malloc(selected_count * sizeof(*filled_face_ids));
    if (filled_face_ids == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_fill_boundary_loops(
            candidate,
            (const henka_authoring_edge_id*)selected_ids,
            selected_count,
            filled_face_ids,
            selected_count,
            &filled_face_count,
            &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, filled_face_ids[0U]);
        if (result == HENKA_SUCCESS)
        {
            candidate = NULL;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        sandbox3d_authoring_object_set_selection_mode(
            object, SANDBOX3D_AUTHORING_SELECTION_FACE);
        result = sandbox3d_authoring_object_replace_component_selection(
            object,
            (const uint32_t*)filled_face_ids,
            filled_face_count,
            filled_face_ids[0U]);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    henka_free(filled_face_ids);
    return result;
}

henka_result sandbox3d_authoring_object_delete_selected_edge(
    sandbox3d_authoring_object* object)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_authoring_edge_id* edge_ids = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    bool use_loose_batch = false;
    bool use_face_batch = false;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (selected_count == 1U)
    {
        const henka_authoring_edge* selected_edge = henka_authoring_mesh_get_edge(
            object->mesh, (henka_authoring_edge_id)selected_ids[0]);
        if (selected_edge == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        use_loose_batch = selected_edge->face_count == 0U;
    }
    else
    {
        const henka_authoring_edge* first_edge = henka_authoring_mesh_get_edge(
            object->mesh, (henka_authoring_edge_id)selected_ids[0]);
        size_t index;
        if (first_edge == NULL || (first_edge->face_count != 0U && first_edge->face_count > 2U))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        use_loose_batch = first_edge->face_count == 0U;
        use_face_batch = !use_loose_batch;
        for (index = 1U; index < selected_count; ++index)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                object->mesh, (henka_authoring_edge_id)selected_ids[index]);
            if (edge == NULL || (edge->face_count == 0U) != use_loose_batch ||
                (edge->face_count != 0U && edge->face_count > 2U))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        if (use_loose_batch || use_face_batch)
        {
            if (selected_count > SIZE_MAX / sizeof(*edge_ids))
            {
                result = HENKA_ERROR_LIMIT;
            }
            else
            {
                edge_ids = henka_malloc(selected_count * sizeof(*edge_ids));
                if (edge_ids == NULL)
                {
                    result = HENKA_ERROR_OUT_OF_MEMORY;
                }
                else
                {
                    size_t index;
                    for (index = 0U; index < selected_count; ++index)
                    {
                        edge_ids[index] = (henka_authoring_edge_id)selected_ids[index];
                    }
                    result = use_face_batch
                        ? henka_authoring_mesh_delete_face_edges(
                              candidate, edge_ids, selected_count, &report)
                        : henka_authoring_mesh_delete_loose_edges(
                              candidate, edge_ids, selected_count, &report);
                }
            }
        }
        else
        {
            result = henka_authoring_mesh_delete_edge(
                candidate, (henka_authoring_edge_id)selected_ids[0], &report);
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    henka_free(edge_ids);
    return result;
}

henka_result sandbox3d_authoring_object_bevel_selected_edge(
    sandbox3d_authoring_object* object)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    bool published = false;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_bevel_edges(
            candidate,
            (const henka_authoring_edge_id*)selected_ids,
            selected_count,
            object->bevel_width,
            &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
        published = result == HENKA_SUCCESS;
    }
    if (result != HENKA_SUCCESS && !published)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_slide_selected_edge_loop(
    sandbox3d_authoring_object* object,
    float factor)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    bool published = false;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE ||
        !isfinite(factor))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_slide_edge_loops(
            candidate,
            (const henka_authoring_edge_id*)selected_ids,
            selected_count,
            factor,
            &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
        published = result == HENKA_SUCCESS;
    }
    if (result != HENKA_SUCCESS && !published)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

static henka_result sandbox3d_authoring_apply_proportional_move_candidate(
    const henka_authoring_mesh* source,
    henka_authoring_mesh* candidate,
    sandbox3d_authoring_selection_mode selection_mode,
    const uint32_t* selected_ids,
    size_t selected_count,
    henka_vec3 offset,
    size_t ring_count)
{
    uint32_t* selected_vertex_ids = NULL;
    uint16_t* distances = NULL;
    uint32_t* queue = NULL;
    size_t vertex_capacity;
    size_t selected_vertex_count = 0U;
    size_t selected_index;
    size_t queue_head = 0U;
    size_t queue_tail = 0U;
    henka_result result;

    if (source == NULL || candidate == NULL || selected_ids == NULL ||
        selected_count == 0U || !sandbox3d_authoring_finite_vec3(offset) ||
        ring_count > 8U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    vertex_capacity = henka_authoring_mesh_get_desc(source).max_vertices;
    if (sandbox3d_authoring_allocate_id_scratch(
            vertex_capacity, &selected_vertex_ids) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_LIMIT;
    }
    for (selected_index = 0U; selected_index < selected_count; ++selected_index)
    {
        const henka_authoring_vertex_id* candidates = NULL;
        size_t candidate_count = 0U;
        if (selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        {
            candidates = &selected_ids[selected_index];
            candidate_count = 1U;
        }
        else if (selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                source, (henka_authoring_edge_id)selected_ids[selected_index]);
            if (edge != NULL)
            {
                candidates = edge->vertices;
                candidate_count = 2U;
            }
        }
        else
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                source, (henka_authoring_face_id)selected_ids[selected_index]);
            if (face != NULL)
            {
                candidates = face->vertices;
                candidate_count = face->corner_count;
            }
        }
        for (size_t candidate_index = 0U;
             candidate_index < candidate_count;
             ++candidate_index)
        {
            (void)sandbox3d_authoring_append_unique_id(
                selected_vertex_ids,
                &selected_vertex_count,
                vertex_capacity,
                candidates[candidate_index]);
        }
    }
    if (selected_vertex_count == 0U)
    {
        henka_free(selected_vertex_ids);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    distances = henka_calloc(vertex_capacity, sizeof(*distances));
    queue = henka_calloc(vertex_capacity, sizeof(*queue));
    if (distances == NULL || queue == NULL)
    {
        henka_free(distances);
        henka_free(queue);
        henka_free(selected_vertex_ids);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (selected_index = 0U; selected_index < vertex_capacity; ++selected_index)
    {
        distances[selected_index] = UINT16_MAX;
    }
    for (selected_index = 0U; selected_index < selected_vertex_count; ++selected_index)
    {
        const uint32_t vertex_id = selected_vertex_ids[selected_index];
        size_t vertex_slot;
        if (henka_authoring_mesh_get_vertex_slot(
                source,
                (henka_authoring_vertex_id)vertex_id,
                &vertex_slot) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto proportional_move_cleanup;
        }
        if (distances[vertex_slot] == UINT16_MAX)
        {
            distances[vertex_slot] = 0U;
            if (queue_tail >= vertex_capacity)
            {
                result = HENKA_ERROR_LIMIT;
                goto proportional_move_cleanup;
            }
            queue[queue_tail++] = vertex_id;
        }
    }
    while (queue_head < queue_tail)
    {
        const uint32_t vertex_id = queue[queue_head++];
        size_t vertex_slot;
        uint16_t distance;
        size_t edge_count;
        size_t edge_index;
        if (henka_authoring_mesh_get_vertex_slot(
                source,
                (henka_authoring_vertex_id)vertex_id,
                &vertex_slot) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto proportional_move_cleanup;
        }
        distance = distances[vertex_slot];
        edge_count = henka_authoring_mesh_get_vertex_edge_count(
            source, (henka_authoring_vertex_id)vertex_id);
        if ((size_t)distance >= ring_count)
        {
            continue;
        }
        for (edge_index = 0U; edge_index < edge_count; ++edge_index)
        {
            henka_authoring_edge_id edge_id;
            const henka_authoring_edge* edge;
            uint32_t neighbor_id;
            size_t neighbor_slot;
            if (henka_authoring_mesh_get_vertex_edge_at(
                    source,
                    (henka_authoring_vertex_id)vertex_id,
                    edge_index,
                    &edge_id) != HENKA_SUCCESS ||
                (edge = henka_authoring_mesh_get_edge(source, edge_id)) == NULL)
            {
                continue;
            }
            neighbor_id = edge->vertices[0] == vertex_id
                ? edge->vertices[1]
                : edge->vertices[0];
            if (henka_authoring_mesh_get_vertex_slot(
                    source,
                    (henka_authoring_vertex_id)neighbor_id,
                    &neighbor_slot) != HENKA_SUCCESS ||
                distances[neighbor_slot] != UINT16_MAX)
            {
                continue;
            }
            distances[neighbor_slot] = (uint16_t)(distance + 1U);
            if (queue_tail >= vertex_capacity)
            {
                result = HENKA_ERROR_LIMIT;
                goto proportional_move_cleanup;
            }
            queue[queue_tail++] = neighbor_id;
        }
    }

    result = HENKA_SUCCESS;
    for (selected_index = 0U; selected_index < vertex_capacity; ++selected_index)
    {
        henka_authoring_vertex_id vertex_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_vertex* vertex;
        const float falloff_denominator = (float)(ring_count + 1U);
        float falloff;
        henka_vec3 position;
        if (distances[selected_index] == UINT16_MAX ||
            (size_t)distances[selected_index] > ring_count ||
            henka_authoring_mesh_get_vertex_id_at(
                source, selected_index, &vertex_id) != HENKA_SUCCESS)
        {
            continue;
        }
        vertex = henka_authoring_mesh_get_vertex(candidate, vertex_id);
        if (vertex == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        falloff = ((float)(ring_count + 1U) -
            (float)distances[selected_index]) / falloff_denominator;
        position = henka_vec3_add(
            vertex->position, henka_vec3_scale(offset, falloff));
        result = henka_authoring_mesh_set_vertex_position(
            candidate, vertex->id, position);
        if (result != HENKA_SUCCESS)
        {
            break;
        }
    }

proportional_move_cleanup:
    henka_free(distances);
    henka_free(queue);
    henka_free(selected_vertex_ids);
    return result;
}

henka_result sandbox3d_authoring_object_apply_proportional_move_candidate(
    const henka_authoring_mesh* source,
    henka_authoring_mesh* candidate,
    sandbox3d_authoring_selection_mode selection_mode,
    const uint32_t* selected_ids,
    size_t selected_count,
    henka_vec3 offset,
    size_t ring_count)
{
    return sandbox3d_authoring_apply_proportional_move_candidate(
        source,
        candidate,
        selection_mode,
        selected_ids,
        selected_count,
        offset,
        ring_count);
}

henka_result sandbox3d_authoring_object_proportional_move_selected_components(
    sandbox3d_authoring_object* object,
    henka_vec3 offset,
    size_t ring_count)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_authoring_mesh* candidate = NULL;
    henka_result result;

    if (object == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_apply_proportional_move_candidate(
            object->mesh,
            candidate,
            object->selection_mode,
            selected_ids,
            selected_count,
            offset,
            ring_count);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(object, candidate, true, object->selected_face);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_smooth_selected_vertices(
    sandbox3d_authoring_object* object,
    float factor)
{
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_VERTEX ||
        !isfinite(factor) || factor < 0.0f || factor > 1.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_smooth_vertices(
            candidate,
            (const henka_authoring_vertex_id*)selected_ids,
            selected_count,
            factor,
            &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(object, candidate, true, object->selected_face);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_select_connected_components(
    sandbox3d_authoring_object* object)
{
    size_t selected_count;
    size_t iteration;
    size_t iteration_limit;

    if (object == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_count = sandbox3d_authoring_object_get_selected_component_count(object);
    if (selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    iteration_limit = object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX
        ? object->selected_vertex_slot_capacity
        : object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE
            ? object->selected_edge_slot_capacity
            : object->selected_face_slot_capacity;

    /* Each successful growth either reaches a fixed point or adds at least
     * one component. The mesh slot capacity bounds this loop even when a
     * malformed topology does not converge. */
    for (iteration = 0U; iteration < iteration_limit; ++iteration)
    {
        const henka_result result =
            sandbox3d_authoring_object_grow_component_selection(object);
        const size_t grown_count =
            sandbox3d_authoring_object_get_selected_component_count(object);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        if (grown_count == selected_count)
        {
            return HENKA_SUCCESS;
        }
        selected_count = grown_count;
    }

    return HENKA_ERROR_LIMIT;
}

static henka_result sandbox3d_authoring_collect_selected_vertices(
    const sandbox3d_authoring_object* object,
    uint32_t** out_vertex_ids,
    size_t* out_vertex_count)
{
    const uint32_t* selected_ids;
    uint32_t* vertex_ids = NULL;
    size_t selected_count = 0U;
    size_t vertex_count = 0U;
    size_t selected_index;
    henka_result result;

    if (out_vertex_ids != NULL) *out_vertex_ids = NULL;
    if (out_vertex_count != NULL) *out_vertex_count = 0U;
    if (object == NULL || out_vertex_ids == NULL || out_vertex_count == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_allocate_id_scratch(
        object->selected_vertex_slot_capacity, &vertex_ids);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    for (selected_index = 0U; selected_index < selected_count; ++selected_index)
    {
        const uint32_t* candidates = NULL;
        size_t candidate_count = 0U;
        if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        {
            candidates = &selected_ids[selected_index];
            candidate_count = 1U;
        }
        else if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                object->mesh, selected_ids[selected_index]);
            if (edge == NULL)
            {
                henka_free(vertex_ids);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            candidates = edge->vertices;
            candidate_count = 2U;
        }
        else
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                object->mesh, selected_ids[selected_index]);
            if (face == NULL)
            {
                henka_free(vertex_ids);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            candidates = face->vertices;
            candidate_count = face->corner_count;
        }
        for (size_t candidate_index = 0U; candidate_index < candidate_count; ++candidate_index)
        {
            if (!sandbox3d_authoring_append_unique_id(
                    vertex_ids,
                    &vertex_count,
                    object->selected_vertex_slot_capacity,
                    candidates[candidate_index]))
            {
                henka_free(vertex_ids);
                return HENKA_ERROR_LIMIT;
            }
        }
    }
    if (vertex_count == 0U)
    {
        henka_free(vertex_ids);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_vertex_ids = vertex_ids;
    *out_vertex_count = vertex_count;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_get_face_centroid(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_vec3* out_centroid)
{
    const henka_authoring_face* face;
    henka_vec3 centroid = {0.0f, 0.0f, 0.0f};
    size_t corner;
    if (mesh == NULL || out_centroid == NULL ||
        (face = henka_authoring_mesh_get_face(mesh, face_id)) == NULL ||
        face->corner_count < 3U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            mesh, face->vertices[corner]);
        if (vertex == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        centroid = henka_vec3_add(centroid, vertex->position);
    }
    *out_centroid = henka_vec3_scale(centroid, 1.0f / (float)face->corner_count);
    return sandbox3d_authoring_finite_vec3(*out_centroid)
        ? HENKA_SUCCESS
        : HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_result sandbox3d_authoring_collect_normal_faces(
    const sandbox3d_authoring_object* object,
    uint32_t** out_face_ids,
    size_t* out_face_count)
{
    uint32_t* selected_ids = NULL;
    size_t selected_count = 0U;
    size_t face_count = 0U;
    size_t selected_index;
    henka_result result;

    if (out_face_ids != NULL) *out_face_ids = NULL;
    if (out_face_count != NULL) *out_face_count = 0U;
    if (object == NULL || out_face_ids == NULL || out_face_count == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_allocate_id_scratch(
        object->selected_face_slot_capacity, &selected_ids);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        const uint32_t* ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
        if (ids == NULL || selected_count == 0U)
        {
            henka_free(selected_ids);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (selected_index = 0U; selected_index < selected_count; ++selected_index)
        {
            if (!sandbox3d_authoring_append_unique_id(
                    selected_ids, &face_count, object->selected_face_slot_capacity, ids[selected_index]))
            {
                henka_free(selected_ids);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    else
    {
        const uint32_t* ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
        if (ids == NULL || selected_count == 0U)
        {
            henka_free(selected_ids);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (selected_index = 0U; selected_index < selected_count; ++selected_index)
        {
            if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
            {
                const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                    object->mesh, ids[selected_index]);
                size_t face_index;
                if (edge == NULL)
                {
                    henka_free(selected_ids);
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                for (face_index = 0U; face_index < edge->face_count; ++face_index)
                {
                    if (!sandbox3d_authoring_append_unique_id(
                            selected_ids, &face_count, object->selected_face_slot_capacity, edge->faces[face_index]))
                    {
                        henka_free(selected_ids);
                        return HENKA_ERROR_INVALID_ARGUMENT;
                    }
                }
            }
            else
            {
                const size_t edge_count = henka_authoring_mesh_get_vertex_edge_count(
                    object->mesh, ids[selected_index]);
                size_t edge_index;
                for (edge_index = 0U; edge_index < edge_count; ++edge_index)
                {
                    henka_authoring_edge_id edge_id;
                    const henka_authoring_edge* edge;
                    size_t face_index;
                    if (henka_authoring_mesh_get_vertex_edge_at(
                            object->mesh, ids[selected_index], edge_index, &edge_id) != HENKA_SUCCESS ||
                        (edge = henka_authoring_mesh_get_edge(object->mesh, edge_id)) == NULL)
                    {
                        henka_free(selected_ids);
                        return HENKA_ERROR_INVALID_ARGUMENT;
                    }
                    for (face_index = 0U; face_index < edge->face_count; ++face_index)
                    {
                        if (!sandbox3d_authoring_append_unique_id(
                                selected_ids, &face_count, object->selected_face_slot_capacity, edge->faces[face_index]))
                        {
                            henka_free(selected_ids);
                            return HENKA_ERROR_INVALID_ARGUMENT;
                        }
                    }
                }
            }
        }
    }
    if (face_count == 0U)
    {
        henka_free(selected_ids);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_face_ids = selected_ids;
    *out_face_count = face_count;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_get_component_pivot(
    const sandbox3d_authoring_object* object,
    const uint32_t* vertex_ids,
    size_t vertex_count,
    sandbox3d_authoring_pivot_mode pivot_mode,
    henka_vec3* out_pivot)
{
    henka_vec3 pivot = {0.0f, 0.0f, 0.0f};
    size_t index;
    if (object == NULL || vertex_ids == NULL || vertex_count == 0U || out_pivot == NULL ||
        pivot_mode < SANDBOX3D_AUTHORING_PIVOT_MEDIAN ||
        pivot_mode > SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL ||
        pivot_mode == SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (pivot_mode == SANDBOX3D_AUTHORING_PIVOT_ACTIVE)
    {
        const uint32_t active_id = object->active_component_id;
        if (!sandbox3d_authoring_current_selection_contains(object, active_id))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(object->mesh, active_id);
            if (vertex == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
            *out_pivot = vertex->position;
            return HENKA_SUCCESS;
        }
        if (object->selection_mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(object->mesh, active_id);
            const henka_authoring_vertex* first;
            const henka_authoring_vertex* second;
            if (edge == NULL ||
                (first = henka_authoring_mesh_get_vertex(object->mesh, edge->vertices[0])) == NULL ||
                (second = henka_authoring_mesh_get_vertex(object->mesh, edge->vertices[1])) == NULL)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            *out_pivot = henka_vec3_scale(henka_vec3_add(first->position, second->position), 0.5f);
            return HENKA_SUCCESS;
        }
        return sandbox3d_authoring_get_face_centroid(
            object->mesh, (henka_authoring_face_id)active_id, out_pivot);
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            object->mesh, (henka_authoring_vertex_id)vertex_ids[index]);
        if (vertex == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        pivot = henka_vec3_add(pivot, vertex->position);
    }
    *out_pivot = henka_vec3_scale(pivot, 1.0f / (float)vertex_count);
    return sandbox3d_authoring_finite_vec3(*out_pivot)
        ? HENKA_SUCCESS
        : HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_result sandbox3d_authoring_get_orientation_axis(
    const sandbox3d_authoring_object* object,
    henka_vec3 requested_axis,
    sandbox3d_authoring_orientation_mode orientation_mode,
    henka_vec3* out_axis)
{
    henka_vec3 axis = requested_axis;
    if (object == NULL || out_axis == NULL ||
        !sandbox3d_authoring_finite_vec3(requested_axis) ||
        orientation_mode < SANDBOX3D_AUTHORING_ORIENTATION_WORLD ||
        orientation_mode > SANDBOX3D_AUTHORING_ORIENTATION_NORMAL ||
        henka_vec3_length(requested_axis) <= 0.000001f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (orientation_mode == SANDBOX3D_AUTHORING_ORIENTATION_WORLD)
    {
        henka_transform transform;
        henka_quat inverse_rotation;
        if (henka_scene_get_entity_transform(object->scene, object->entity, &transform) != HENKA_SUCCESS ||
            !sandbox3d_authoring_finite_vec3(transform.position) ||
            !sandbox3d_authoring_finite_vec3(transform.scale) ||
            !isfinite(transform.rotation.x) || !isfinite(transform.rotation.y) ||
            !isfinite(transform.rotation.z) || !isfinite(transform.rotation.w))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        inverse_rotation = (henka_quat){
            -transform.rotation.x, -transform.rotation.y,
            -transform.rotation.z, transform.rotation.w};
        axis = henka_quat_rotate_vec3(inverse_rotation, requested_axis);
    }
    else if (orientation_mode == SANDBOX3D_AUTHORING_ORIENTATION_NORMAL)
    {
        uint32_t* face_ids = NULL;
        size_t face_count = 0U;
        size_t face_index;
        henka_vec3 weighted_normal = {0.0f, 0.0f, 0.0f};
        if (sandbox3d_authoring_collect_normal_faces(
                object, &face_ids, &face_count) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (face_index = 0U; face_index < face_count; ++face_index)
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                object->mesh, (henka_authoring_face_id)face_ids[face_index]);
            const henka_authoring_vertex* first;
            size_t corner;
            if (face == NULL || face->corner_count < 3U ||
                (first = henka_authoring_mesh_get_vertex(object->mesh, face->vertices[0])) == NULL)
            {
                henka_free(face_ids);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (corner = 1U; corner + 1U < face->corner_count; ++corner)
            {
                const henka_authoring_vertex* second = henka_authoring_mesh_get_vertex(
                    object->mesh, face->vertices[corner]);
                const henka_authoring_vertex* third = henka_authoring_mesh_get_vertex(
                    object->mesh, face->vertices[corner + 1U]);
                if (second == NULL || third == NULL)
                {
                    henka_free(face_ids);
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                weighted_normal = henka_vec3_add(weighted_normal, henka_vec3_cross(
                    henka_vec3_subtract(second->position, first->position),
                    henka_vec3_subtract(third->position, first->position)));
            }
        }
        henka_free(face_ids);
        if (henka_vec3_length(weighted_normal) <= 0.000001f)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        axis = weighted_normal;
    }
    if (henka_vec3_length(axis) <= 0.000001f || !sandbox3d_authoring_finite_vec3(axis))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_axis = henka_vec3_normalize(axis);
    return sandbox3d_authoring_finite_vec3(*out_axis)
        ? HENKA_SUCCESS
        : HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_vec3 sandbox3d_authoring_gizmo_local_to_world(
    henka_transform world, henka_vec3 point)
{
    return henka_vec3_add(world.position, henka_quat_rotate_vec3(world.rotation,
        (henka_vec3){point.x * world.scale.x, point.y * world.scale.y, point.z * world.scale.z}));
}

static henka_quat sandbox3d_authoring_gizmo_inverse_rotation(henka_quat q)
{
    return (henka_quat){-q.x, -q.y, -q.z, q.w};
}

static henka_result sandbox3d_authoring_gizmo_world_transform(
    const sandbox3d_authoring_object* object, henka_transform* out)
{
    if (!object || !out ||
        henka_scene_get_entity_world_transform(object->scene, object->entity, out) != HENKA_SUCCESS ||
        !sandbox3d_authoring_finite_vec3(out->position) ||
        !sandbox3d_authoring_finite_vec3(out->scale) ||
        fabsf(out->scale.x) <= 0.000001f || fabsf(out->scale.y) <= 0.000001f ||
        fabsf(out->scale.z) <= 0.000001f)
        return HENKA_ERROR_INVALID_STATE;
    return HENKA_SUCCESS;
}

bool sandbox3d_authoring_transform_winding_normal(
    henka_transform transform, henka_vec3 normal, henka_vec3* out_normal)
{
    if (out_normal == NULL) return false;
    const double x = (double)normal.x * transform.scale.y * transform.scale.z;
    const double y = (double)normal.y * transform.scale.z * transform.scale.x;
    const double z = (double)normal.z * transform.scale.x * transform.scale.y;
    const double length = hypot(hypot(x, y), z);
    if (!isfinite(length) || length <= 0.0)
    {
        return false;
    }
    *out_normal = henka_quat_rotate_vec3(transform.rotation,
        (henka_vec3){(float)(x / length), (float)(y / length), (float)(z / length)});
    return sandbox3d_authoring_finite_vec3(*out_normal);
}

henka_result sandbox3d_authoring_object_get_component_gizmo_frame(
    const sandbox3d_authoring_object* object,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode,
    henka_vec3* out_world_pivot,
    henka_quat* out_world_basis)
{
    henka_transform world;
    uint32_t* vertices = NULL;
    size_t count = 0U;
    henka_vec3 pivot = {0};
    henka_result result = sandbox3d_authoring_gizmo_world_transform(object, &world);
    if (result != HENKA_SUCCESS || !out_world_pivot || !out_world_basis ||
        orientation_mode < SANDBOX3D_AUTHORING_ORIENTATION_WORLD ||
        orientation_mode > SANDBOX3D_AUTHORING_ORIENTATION_NORMAL ||
        (pivot_mode == SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL &&
         object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE))
        return HENKA_ERROR_INVALID_ARGUMENT;
    result = sandbox3d_authoring_collect_selected_vertices(object, &vertices, &count);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_get_component_pivot(object, vertices, count,
            pivot_mode == SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL ?
            SANDBOX3D_AUTHORING_PIVOT_MEDIAN : pivot_mode, &pivot);
    henka_free(vertices);
    if (result != HENKA_SUCCESS) return result;
    *out_world_pivot = sandbox3d_authoring_gizmo_local_to_world(world, pivot);
    *out_world_basis = henka_quat_identity();
    if (orientation_mode == SANDBOX3D_AUTHORING_ORIENTATION_LOCAL)
        *out_world_basis = world.rotation;
    else if (orientation_mode == SANDBOX3D_AUTHORING_ORIENTATION_NORMAL)
    {
        henka_vec3 normal;
        result = sandbox3d_authoring_get_orientation_axis(object,
            (henka_vec3){0,0,1}, SANDBOX3D_AUTHORING_ORIENTATION_NORMAL, &normal);
        if (result != HENKA_SUCCESS) return result;
        if (!sandbox3d_authoring_transform_winding_normal(world, normal, &normal))
            return HENKA_ERROR_NUMERIC_RANGE;
        const float cosine = fmaxf(-1.0f, fminf(1.0f, normal.z));
        if (cosine < -0.999999f)
            *out_world_basis = henka_quat_from_axis_angle((henka_vec3){1,0,0}, HENKA_PI);
        else if (cosine < 0.999999f)
            *out_world_basis = henka_quat_from_axis_angle(
                henka_vec3_normalize(henka_vec3_cross((henka_vec3){0,0,1}, normal)), acosf(cosine));
    }
    return sandbox3d_authoring_finite_vec3(*out_world_pivot) ? HENKA_SUCCESS : HENKA_ERROR_NUMERIC_RANGE;
}

static henka_result sandbox3d_authoring_gizmo_transform_vertex(
    const sandbox3d_authoring_object* object, henka_authoring_mesh* candidate,
    uint32_t id, henka_transform world, henka_vec3 pivot,
    henka_quat basis, henka_vec3 translation, henka_quat rotation, henka_vec3 scale)
{
    const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(object->mesh, id);
    if (!vertex) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_vec3 point = sandbox3d_authoring_gizmo_local_to_world(world, vertex->position);
    henka_vec3 relative = henka_quat_rotate_vec3(sandbox3d_authoring_gizmo_inverse_rotation(basis),
        henka_vec3_subtract(point, pivot));
    relative = henka_quat_rotate_vec3(rotation,
        (henka_vec3){relative.x*scale.x, relative.y*scale.y, relative.z*scale.z});
    const henka_vec3 changed_world = henka_vec3_add(pivot, henka_quat_rotate_vec3(basis,
        henka_vec3_add(relative, translation)));
    henka_vec3 local = henka_quat_rotate_vec3(sandbox3d_authoring_gizmo_inverse_rotation(world.rotation),
        henka_vec3_subtract(changed_world, world.position));
    local = (henka_vec3){local.x/world.scale.x, local.y/world.scale.y, local.z/world.scale.z};
    return henka_authoring_mesh_set_vertex_position(candidate, id, local);
}

/* Individual origins require disjoint faces. The selected vertex set is
 * unique, so any excess corners would transform a shared vertex twice. */
static bool sandbox3d_individual_faces_disjoint(
    const sandbox3d_authoring_object* object, const uint32_t* ids,
    size_t face_count, size_t remaining_vertices)
{
    if (object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE || !ids || !face_count)
        return false;
    for (size_t i = 0; i < face_count; ++i)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(object->mesh, ids[i]);
        if (!face || face->corner_count > remaining_vertices) return false;
        remaining_vertices -= face->corner_count;
    }
    return remaining_vertices == 0;
}

henka_result sandbox3d_authoring_object_preview_component_gizmo(
    sandbox3d_authoring_object* object,
    sandbox3d_authoring_pivot_mode pivot_mode,
    henka_quat world_basis,
    henka_vec3 basis_translation,
    henka_quat basis_rotation,
    henka_vec3 basis_scale)
{
    henka_transform world;
    henka_authoring_mesh* candidate = NULL;
    uint32_t* vertices = NULL;
    size_t count = 0U;
    henka_vec3 pivot = {0};
    henka_result result = sandbox3d_authoring_gizmo_world_transform(object, &world);
    if (result != HENKA_SUCCESS || !sandbox3d_authoring_finite_vec3(basis_translation) ||
        !sandbox3d_authoring_finite_vec3(basis_scale) ||
        basis_scale.x <= 0.0f || basis_scale.y <= 0.0f || basis_scale.z <= 0.0f ||
        !isfinite(world_basis.x) || !isfinite(world_basis.y) || !isfinite(world_basis.z) || !isfinite(world_basis.w) ||
        !isfinite(basis_rotation.x) || !isfinite(basis_rotation.y) || !isfinite(basis_rotation.z) || !isfinite(basis_rotation.w))
        return HENKA_ERROR_INVALID_ARGUMENT;
    world_basis = henka_quat_normalize(world_basis);
    basis_rotation = henka_quat_normalize(basis_rotation);
    result = sandbox3d_authoring_collect_selected_vertices(object, &vertices, &count);
    if (result != HENKA_SUCCESS) return result;
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS && pivot_mode == SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL)
    {
        size_t face_count = 0U;
        const uint32_t* face_ids = sandbox3d_authoring_selected_ids_const(object, &face_count);
        if (!sandbox3d_individual_faces_disjoint(object, face_ids, face_count, count))
            result = HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t i=0U; result==HENKA_SUCCESS && i<face_count; ++i)
        {
            const henka_authoring_face* face=henka_authoring_mesh_get_face(object->mesh, face_ids[i]);
            result = sandbox3d_authoring_get_face_centroid(object->mesh, face->id, &pivot);
            if (result != HENKA_SUCCESS) break;
            pivot = sandbox3d_authoring_gizmo_local_to_world(world,pivot);
            for (size_t j=0U; result==HENKA_SUCCESS && j<face->corner_count; ++j)
                result = sandbox3d_authoring_gizmo_transform_vertex(object,candidate,face->vertices[j],
                    world,pivot,world_basis,basis_translation,basis_rotation,basis_scale);
        }
    }
    else if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_get_component_pivot(object, vertices, count, pivot_mode, &pivot);
        if (result == HENKA_SUCCESS)
        {
            pivot = sandbox3d_authoring_gizmo_local_to_world(world, pivot);
            for (size_t i=0U; result==HENKA_SUCCESS && i<count; ++i)
                result = sandbox3d_authoring_gizmo_transform_vertex(object,candidate,vertices[i],
                    world,pivot,world_basis,basis_translation,basis_rotation,basis_scale);
        }
    }
    henka_free(vertices);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_object_preview_candidate(object,candidate);
    if (result != HENKA_SUCCESS)
        henka_authoring_mesh_destroy(candidate);
    return result;
}

static henka_vec3 sandbox3d_authoring_apply_component_transform(
    henka_vec3 position,
    henka_vec3 pivot,
    henka_vec3 scale,
    henka_quat rotation)
{
    henka_vec3 relative = henka_vec3_subtract(position, pivot);
    relative = (henka_vec3){
        relative.x * scale.x,
        relative.y * scale.y,
        relative.z * scale.z};
    relative = henka_quat_rotate_vec3(rotation, relative);
    return henka_vec3_add(pivot, relative);
}

static henka_result sandbox3d_authoring_apply_component_transform_candidate(
    const sandbox3d_authoring_object* object,
    henka_authoring_mesh* candidate,
    henka_vec3 scale,
    henka_vec3 axis,
    float radians,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode)
{
    uint32_t* vertex_ids = NULL;
    size_t vertex_count = 0U;
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_vec3 local_axis;
    henka_quat rotation;
    henka_vec3 pivot = {0.0f, 0.0f, 0.0f};
    size_t index;
    henka_result result;

    if (object == NULL || candidate == NULL || !sandbox3d_authoring_finite_vec3(scale) ||
        scale.x <= 0.0f || scale.y <= 0.0f || scale.z <= 0.0f ||
        scale.x > 4.0f || scale.y > 4.0f || scale.z > 4.0f ||
        !isfinite(radians) || pivot_mode < SANDBOX3D_AUTHORING_PIVOT_MEDIAN ||
        pivot_mode > SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL ||
        (pivot_mode == SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL &&
         object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_collect_selected_vertices(
        object, &vertex_ids, &vertex_count);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    const bool per_face_normal = pivot_mode == SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL &&
        orientation_mode == SANDBOX3D_AUTHORING_ORIENTATION_NORMAL;
    /* Opposing selected faces need no common rotation axis. */
    result = sandbox3d_authoring_get_orientation_axis(object, axis,
        per_face_normal ? SANDBOX3D_AUTHORING_ORIENTATION_LOCAL : orientation_mode, &local_axis);
    if (pivot_mode == SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL &&
        !sandbox3d_individual_faces_disjoint(object, selected_ids, selected_count, vertex_count))
        result = HENKA_ERROR_INVALID_ARGUMENT;
    if (result != HENKA_SUCCESS)
    {
        henka_free(vertex_ids);
        return result;
    }
    rotation = henka_quat_from_axis_angle(local_axis, radians);
    if (pivot_mode != SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL)
    {
        result = sandbox3d_authoring_get_component_pivot(
            object, vertex_ids, vertex_count, pivot_mode, &pivot);
        if (result != HENKA_SUCCESS)
        {
            henka_free(vertex_ids);
            return result;
        }
    }
    result = HENKA_SUCCESS;
    if (pivot_mode == SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL)
    {
        for (index = 0U; index < selected_count && result == HENKA_SUCCESS; ++index)
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                object->mesh, (henka_authoring_face_id)selected_ids[index]);
            size_t corner;
            if (face == NULL || sandbox3d_authoring_get_face_centroid(
                    object->mesh, face->id, &pivot) != HENKA_SUCCESS)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            henka_vec3 face_axis = local_axis;
            if (per_face_normal)
            {
                result = henka_authoring_mesh_get_face_normal(object->mesh, face->id, &face_axis);
                if (result != HENKA_SUCCESS) break;
            }
            const henka_quat face_rotation = henka_quat_from_axis_angle(face_axis, radians);
            for (corner = 0U; corner < face->corner_count && result == HENKA_SUCCESS; ++corner)
            {
                const henka_authoring_vertex_id vertex_id = face->vertices[corner];
                const henka_authoring_vertex* candidate_vertex = henka_authoring_mesh_get_vertex(
                    candidate, vertex_id);
                henka_vec3 transformed;
                if (candidate_vertex == NULL)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    break;
                }
                transformed = sandbox3d_authoring_apply_component_transform(
                    candidate_vertex->position,
                    pivot,
                    scale,
                    face_rotation);
                result = henka_authoring_mesh_set_vertex_position(
                    candidate, vertex_id, transformed);
            }
        }
    }
    else
    {
        for (index = 0U; index < vertex_count && result == HENKA_SUCCESS; ++index)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                candidate, (henka_authoring_vertex_id)vertex_ids[index]);
            if (vertex == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            result = henka_authoring_mesh_set_vertex_position(
                candidate,
                vertex->id,
                sandbox3d_authoring_apply_component_transform(
                    vertex->position, pivot, scale, rotation));
        }
    }
    henka_free(vertex_ids);
    return result;
}

henka_result sandbox3d_authoring_object_apply_component_transform_candidate(
    const sandbox3d_authoring_object* object,
    henka_authoring_mesh* candidate,
    henka_vec3 scale,
    henka_vec3 axis,
    float radians,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode)
{
    return sandbox3d_authoring_apply_component_transform_candidate(
        object,
        candidate,
        scale,
        axis,
        radians,
        pivot_mode,
        orientation_mode);
}

static henka_result sandbox3d_authoring_transform_selected_components(
    sandbox3d_authoring_object* object,
    henka_vec3 scale,
    henka_vec3 axis,
    float radians,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode)
{
    henka_authoring_mesh* candidate = NULL;
    henka_result result;

    if (object == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_apply_component_transform_candidate(
            object,
            candidate,
            scale,
            axis,
            radians,
            pivot_mode,
            orientation_mode);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_scale_selected_components_with_pivot(
    sandbox3d_authoring_object* object,
    henka_vec3 scale,
    sandbox3d_authoring_pivot_mode pivot_mode)
{
    return sandbox3d_authoring_transform_selected_components(
        object,
        scale,
        (henka_vec3){0.0f, 1.0f, 0.0f},
        0.0f,
        pivot_mode,
        SANDBOX3D_AUTHORING_ORIENTATION_LOCAL);
}

henka_result sandbox3d_authoring_object_scale_selected_components(
    sandbox3d_authoring_object* object,
    henka_vec3 scale)
{
    return sandbox3d_authoring_object_scale_selected_components_with_pivot(
        object, scale, SANDBOX3D_AUTHORING_PIVOT_MEDIAN);
}

henka_result sandbox3d_authoring_object_rotate_selected_components(
    sandbox3d_authoring_object* object,
    henka_vec3 axis,
    float radians,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode)
{
    return sandbox3d_authoring_transform_selected_components(
        object,
        (henka_vec3){1.0f, 1.0f, 1.0f},
        axis,
        radians,
        pivot_mode,
        orientation_mode);
}

static bool sandbox3d_authoring_valid_region_transform(
    const sandbox3d_authoring_region_transform* transform)
{
    return transform != NULL &&
        sandbox3d_authoring_finite_vec3(transform->minimum) &&
        sandbox3d_authoring_finite_vec3(transform->maximum) &&
        sandbox3d_authoring_finite_vec3(transform->pivot) &&
        sandbox3d_authoring_finite_vec3(transform->scale) &&
        sandbox3d_authoring_finite_vec3(transform->offset) &&
        transform->minimum.x <= transform->maximum.x &&
        transform->minimum.y <= transform->maximum.y &&
        transform->minimum.z <= transform->maximum.z &&
        transform->scale.x > 0.0f && transform->scale.y > 0.0f && transform->scale.z > 0.0f &&
        transform->scale.x <= 4.0f && transform->scale.y <= 4.0f && transform->scale.z <= 4.0f;
}

henka_result sandbox3d_authoring_object_transform_vertex_regions(
    sandbox3d_authoring_object* object,
    const sandbox3d_authoring_region_transform* transforms,
    size_t transform_count,
    size_t* out_affected_vertices)
{
    henka_authoring_mesh* candidate = NULL;
    size_t affected_vertices = 0U;
    size_t transform_index;
    size_t vertex_slot;
    henka_authoring_mesh_desc desc;
    henka_result result;

    if (out_affected_vertices != NULL)
    {
        *out_affected_vertices = 0U;
    }
    if (object == NULL || transforms == NULL || transform_count == 0U ||
        transform_count > SANDBOX3D_AUTHORING_MAX_REGION_TRANSFORMS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (transform_index = 0U; transform_index < transform_count; ++transform_index)
    {
        if (!sandbox3d_authoring_valid_region_transform(&transforms[transform_index]))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    desc = henka_authoring_mesh_get_desc(candidate);
    for (vertex_slot = 0U; vertex_slot < desc.max_vertices; ++vertex_slot)
    {
        henka_authoring_vertex_id vertex_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_vertex* vertex;
        henka_vec3 original_position;
        henka_vec3 position;
        bool matched = false;

        if (henka_authoring_mesh_get_vertex_id_at(
                candidate, vertex_slot, &vertex_id) != HENKA_SUCCESS)
        {
            continue;
        }
        vertex = henka_authoring_mesh_get_vertex(candidate, vertex_id);
        if (vertex == NULL)
        {
            continue;
        }
        original_position = vertex->position;
        position = original_position;
        for (transform_index = 0U; transform_index < transform_count; ++transform_index)
        {
            const sandbox3d_authoring_region_transform* transform = &transforms[transform_index];
            henka_vec3 relative;
            if (original_position.x < transform->minimum.x || original_position.x > transform->maximum.x ||
                original_position.y < transform->minimum.y || original_position.y > transform->maximum.y ||
                original_position.z < transform->minimum.z || original_position.z > transform->maximum.z)
            {
                continue;
            }
            relative = (henka_vec3){
                position.x - transform->pivot.x,
                position.y - transform->pivot.y,
                position.z - transform->pivot.z};
            position = (henka_vec3){
                transform->pivot.x + relative.x * transform->scale.x + transform->offset.x,
                transform->pivot.y + relative.y * transform->scale.y + transform->offset.y,
                transform->pivot.z + relative.z * transform->scale.z + transform->offset.z};
            matched = true;
        }
        if (!matched)
        {
            continue;
        }
        result = henka_authoring_mesh_set_vertex_position(candidate, vertex->id, position);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
            return result;
        }
        ++affected_vertices;
    }
    if (affected_vertices == 0U)
    {
        henka_authoring_mesh_destroy(candidate);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_publish_candidate(object, candidate, true, object->selected_face);
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
        return result;
    }
    if (out_affected_vertices != NULL)
    {
        *out_affected_vertices = affected_vertices;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_transform_vertex_region(
    sandbox3d_authoring_object* object,
    const sandbox3d_authoring_region_transform* transform,
    size_t* out_affected_vertices)
{
    return sandbox3d_authoring_object_transform_vertex_regions(
        object, transform, 1U, out_affected_vertices);
}

static henka_result sandbox3d_authoring_merge_selected_vertices(
    sandbox3d_authoring_object* object,
    bool by_distance,
    henka_authoring_vertex_merge_mode mode)
{
    henka_authoring_mesh* candidate = NULL;
    const uint32_t* selected_ids;
    henka_authoring_vertex_id* survivors = NULL;
    henka_authoring_modeling_report report = {0};
    size_t selected_count = 0U;
    size_t survivor_count = 0U;
    uint32_t prior_active;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count < 2U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    survivors = henka_malloc(selected_count * sizeof(*survivors));
    if (survivors == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    prior_active = object->active_component_id;
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = by_distance
            ? henka_authoring_mesh_merge_vertices_by_distance(
                candidate,
                (const henka_authoring_vertex_id*)selected_ids,
                selected_count,
                object->merge_distance,
                survivors,
                selected_count,
                &survivor_count,
                &report)
            : henka_authoring_mesh_merge_vertices(
                candidate,
                (const henka_authoring_vertex_id*)selected_ids,
                selected_count,
                mode,
                (henka_authoring_vertex_id)prior_active,
                survivors,
                selected_count,
                &survivor_count,
                &report);
    }
    if (result == HENKA_SUCCESS && !report.changed)
    {
        henka_authoring_mesh_destroy(candidate);
        henka_free(survivors);
        return HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
        if (result == HENKA_SUCCESS)
        {
            uint32_t active_hint = survivor_count > 0U ? survivors[0] : HENKA_AUTHORING_INVALID_ID;
            if (henka_authoring_mesh_get_vertex(object->mesh, (henka_authoring_vertex_id)prior_active) != NULL)
            {
                active_hint = prior_active;
            }
            result = sandbox3d_authoring_replace_current_selection(
                object, survivors, survivor_count, active_hint);
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    henka_free(survivors);
    return result;
}

henka_result sandbox3d_authoring_object_merge_selected_vertices_center(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_merge_selected_vertices(
        object, false, HENKA_AUTHORING_VERTEX_MERGE_CENTER);
}

henka_result sandbox3d_authoring_object_merge_selected_vertices_active(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_merge_selected_vertices(
        object, false, HENKA_AUTHORING_VERTEX_MERGE_ACTIVE);
}

henka_result sandbox3d_authoring_object_merge_selected_vertices_by_distance(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_merge_selected_vertices(
        object, true, HENKA_AUTHORING_VERTEX_MERGE_CENTER);
}

typedef enum sandbox3d_selected_vertex_topology_operation
{
    SANDBOX3D_SELECTED_VERTEX_DISSOLVE = 0,
    SANDBOX3D_SELECTED_VERTEX_DELETE,
    SANDBOX3D_SELECTED_VERTEX_CONNECT
} sandbox3d_selected_vertex_topology_operation;

static henka_result sandbox3d_authoring_apply_selected_vertex_topology(
    sandbox3d_authoring_object* object,
    sandbox3d_selected_vertex_topology_operation operation)
{
    const uint32_t* selected_ids;
    henka_authoring_vertex_id* vertex_ids = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    size_t selected_count = 0U;
    size_t index;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U ||
        (operation == SANDBOX3D_SELECTED_VERTEX_CONNECT && selected_count != 2U))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    vertex_ids = henka_malloc(selected_count * sizeof(*vertex_ids));
    if (vertex_ids == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    for (index = 0U; index < selected_count; ++index)
    {
        vertex_ids[index] = (henka_authoring_vertex_id)selected_ids[index];
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        if (operation == SANDBOX3D_SELECTED_VERTEX_DISSOLVE)
        {
            result = henka_authoring_mesh_dissolve_vertices(
                candidate, vertex_ids, selected_count, &report);
        }
        else if (operation == SANDBOX3D_SELECTED_VERTEX_DELETE)
        {
            result = henka_authoring_mesh_delete_vertices(
                candidate, vertex_ids, selected_count, &report);
        }
        else
        {
            henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
            result = henka_authoring_mesh_connect_vertices(
                candidate, vertex_ids[0], vertex_ids[1], &new_face_id, &report);
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    henka_free(vertex_ids);
    return result;
}

henka_result sandbox3d_authoring_object_dissolve_selected_vertices(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_apply_selected_vertex_topology(
        object, SANDBOX3D_SELECTED_VERTEX_DISSOLVE);
}

henka_result sandbox3d_authoring_object_delete_selected_vertices(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_apply_selected_vertex_topology(
        object, SANDBOX3D_SELECTED_VERTEX_DELETE);
}

henka_result sandbox3d_authoring_object_connect_selected_vertices(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_apply_selected_vertex_topology(
        object, SANDBOX3D_SELECTED_VERTEX_CONNECT);
}

henka_result sandbox3d_authoring_object_bevel_selected_vertices(
    sandbox3d_authoring_object* object)
{
    const uint32_t* selected_ids;
    henka_authoring_vertex_id* result_vertices = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    size_t selected_count = 0U;
    size_t result_count = 0U;
    size_t index;
    bool published = false;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_VERTEX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U || object->selected_vertex_slot_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result_vertices = henka_malloc(object->selected_vertex_slot_capacity * sizeof(*result_vertices));
    if (result_vertices == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_bevel_vertices(
            candidate,
            (const henka_authoring_vertex_id*)selected_ids,
            selected_count,
            object->bevel_width,
            result_vertices,
            object->selected_vertex_slot_capacity,
            &result_count,
            &report);
    }
    if (result == HENKA_SUCCESS)
    {
        for (index = 0U; index < result_count; ++index)
        {
            if (henka_authoring_mesh_get_vertex(candidate, result_vertices[index]) == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
        published = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_replace_current_selection(
            object, result_vertices, result_count,
            result_count > 0U ? result_vertices[0] : HENKA_AUTHORING_INVALID_ID);
    }
    if (result != HENKA_SUCCESS && !published) henka_authoring_mesh_destroy(candidate);
    henka_free(result_vertices);
    return result;
}

henka_result sandbox3d_authoring_object_extrude_selected_vertex(
    sandbox3d_authoring_object* object,
    float distance)
{
    const uint32_t* selected_ids;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report = {0};
    sandbox3d_authoring_component_selection_snapshot after_snapshot = {0};
    henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    size_t selected_count = 0U;
    bool published = false;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_VERTEX ||
        !isfinite(distance))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count != 1U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_capture_component_selection_history_slot(
        object, object->selection_history_cursor);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_clone(object->mesh, &candidate);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_extrude_vertex(
            candidate,
            (henka_authoring_vertex_id)selected_ids[0U],
            distance,
            &new_vertex_id,
            &report);
    }
    if (result == HENKA_SUCCESS &&
        (new_vertex_id == HENKA_AUTHORING_INVALID_ID ||
         henka_authoring_mesh_get_vertex(candidate, new_vertex_id) == NULL))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after_snapshot.ids = henka_malloc(sizeof(*after_snapshot.ids));
        if (after_snapshot.ids == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
        }
        else
        {
            after_snapshot.mode = SANDBOX3D_AUTHORING_SELECTION_VERTEX;
            after_snapshot.active_component_id = new_vertex_id;
            after_snapshot.ids[0U] = new_vertex_id;
            after_snapshot.count = 1U;
            after_snapshot.valid = true;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        /* Ensure the post-commit selection replacement cannot allocate after
         * the candidate mesh has become authoritative. */
        result = sandbox3d_authoring_selection_reserve_ids(
            &object->selected_vertices,
            &object->selected_vertex_capacity,
            1U,
            object->selected_vertex_slot_capacity);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
        published = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_replace_current_selection(
            object, after_snapshot.ids, after_snapshot.count, new_vertex_id);
        if (result == HENKA_SUCCESS)
        {
            sandbox3d_authoring_destroy_component_selection_snapshot(
                &object->component_selection_history[object->selection_history_cursor]);
            object->component_selection_history[object->selection_history_cursor] = after_snapshot;
            after_snapshot.ids = NULL;
        }
    }
    if (result != HENKA_SUCCESS && !published)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    sandbox3d_authoring_destroy_component_selection_snapshot(&after_snapshot);
    return result;
}

float sandbox3d_authoring_object_get_bevel_width(
    const sandbox3d_authoring_object* object)
{
    return object != NULL ? object->bevel_width : 0.05f;
}

henka_result sandbox3d_authoring_object_set_bevel_width(
    sandbox3d_authoring_object* object,
    float width)
{
    if (object == NULL || !isfinite(width) || width <= 0.0f || width > 1000000.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    object->bevel_width = width;
    return HENKA_SUCCESS;
}

float sandbox3d_authoring_object_get_merge_distance(
    const sandbox3d_authoring_object* object)
{
    return object != NULL ? object->merge_distance : 0.001f;
}

henka_result sandbox3d_authoring_object_set_merge_distance(
    sandbox3d_authoring_object* object,
    float distance)
{
    if (object == NULL || !isfinite(distance) || distance <= 0.0f || distance > 1000000.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    object->merge_distance = distance;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_object_pick_face(
    sandbox3d_authoring_object* object,
    henka_ray ray,
    float maximum_distance)
{
    henka_transform transform;
    uint32_t nearest_face = HENKA_AUTHORING_INVALID_ID;
    henka_result result;

    if (object == NULL || object->mesh == NULL || !isfinite(maximum_distance) ||
        maximum_distance <= 0.0f ||
        !sandbox3d_authoring_finite_vec3(ray.origin) || !sandbox3d_authoring_finite_vec3(ray.direction) ||
        henka_vec3_length(ray.direction) <= 0.000001f ||
        henka_scene_get_entity_transform(object->scene, object->entity, &transform) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    ray.direction = henka_vec3_normalize(ray.direction);
    float distance = maximum_distance;
    result = sandbox3d_authoring_object_find_face_component(
        object->mesh, ray, transform, maximum_distance, &nearest_face, &distance, NULL, true, NULL);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_test_surface_visibility(object, ray, distance);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    object->selection_mode = SANDBOX3D_AUTHORING_SELECTION_FACE;
    return sandbox3d_authoring_object_select_component(object, nearest_face, false);
}

henka_result sandbox3d_authoring_object_select_face(
    sandbox3d_authoring_object* object,
    henka_authoring_face_id face_id)
{
    if (object == NULL || henka_authoring_mesh_get_face(object->mesh, face_id) == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    object->selection_mode = SANDBOX3D_AUTHORING_SELECTION_FACE;
    return sandbox3d_authoring_object_select_component(object, face_id, false);
}

static bool sandbox3d_authoring_face_centroid(
    const sandbox3d_authoring_object* object,
    henka_authoring_face_id face_id,
    henka_vec3* out_centroid)
{
    const henka_authoring_face* face;
    henka_authoring_mesh_desc desc;
    henka_vec3 centroid = {0.0f, 0.0f, 0.0f};
    size_t corner;

    if (object == NULL || object->mesh == NULL || out_centroid == NULL)
    {
        return false;
    }
    desc = henka_authoring_mesh_get_desc(object->mesh);
    face = henka_authoring_mesh_get_face(object->mesh, face_id);
    if (face == NULL || !face->active || face->vertices == NULL ||
        face->corner_count < 3U || face->corner_count > desc.max_face_corners)
    {
        return false;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            object->mesh, face->vertices[corner]);
        if (vertex == NULL || !sandbox3d_authoring_finite_vec3(vertex->position))
        {
            return false;
        }
        centroid = henka_vec3_add(centroid, vertex->position);
    }
    *out_centroid = henka_vec3_scale(
        centroid, 1.0f / (float)face->corner_count);
    return sandbox3d_authoring_finite_vec3(*out_centroid);
}

henka_result sandbox3d_authoring_object_select_extreme_face(
    sandbox3d_authoring_object* object,
    henka_vec3 local_axis,
    bool maximum)
{
    henka_authoring_face_id best_face = HENKA_AUTHORING_INVALID_ID;
    float best_score = maximum ? -FLT_MAX : FLT_MAX;
    const float axis_length = henka_vec3_length(local_axis);
    henka_authoring_mesh_desc desc;
    size_t face_slot;

    if (object == NULL || object->mesh == NULL ||
        !sandbox3d_authoring_finite_vec3(local_axis) || axis_length <= 0.000001f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    local_axis = henka_vec3_scale(local_axis, 1.0f / axis_length);
    desc = henka_authoring_mesh_get_desc(object->mesh);

    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        henka_vec3 centroid;
        float score;
        if (henka_authoring_mesh_get_face_id_at(
                object->mesh, face_slot, &face_id) != HENKA_SUCCESS ||
            !sandbox3d_authoring_face_centroid(object, face_id, &centroid))
        {
            continue;
        }
        score = henka_vec3_dot(centroid, local_axis);
        if (best_face == HENKA_AUTHORING_INVALID_ID ||
            (maximum && score > best_score) ||
            (!maximum && score < best_score))
        {
            best_face = face_id;
            best_score = score;
        }
    }
    if (best_face == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_UNKNOWN;
    }
    return sandbox3d_authoring_object_select_face(object, best_face);
}

henka_result sandbox3d_authoring_object_select_extreme_face_band(
    sandbox3d_authoring_object* object,
    henka_vec3 local_axis,
    bool maximum,
    float band_width)
{
    uint32_t* selected_ids = NULL;
    size_t selected_count = 0U;
    size_t bytes = 0U;
    float extreme_score = maximum ? -FLT_MAX : FLT_MAX;
    const float axis_length = henka_vec3_length(local_axis);
    henka_authoring_mesh_desc desc;
    size_t face_slot;
    henka_result result;

    if (object == NULL || object->mesh == NULL ||
        !sandbox3d_authoring_finite_vec3(local_axis) || axis_length <= 0.000001f ||
        !isfinite(band_width) || band_width <= 0.0f || band_width > 100.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    local_axis = henka_vec3_scale(local_axis, 1.0f / axis_length);
    desc = henka_authoring_mesh_get_desc(object->mesh);
    if (desc.max_faces == 0U ||
        !henka_checked_size_multiply(
            desc.max_faces, sizeof(*selected_ids), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    selected_ids = (uint32_t*)henka_calloc(desc.max_faces, sizeof(*selected_ids));
    if (selected_ids == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        henka_vec3 centroid;
        if (henka_authoring_mesh_get_face_id_at(
                object->mesh, face_slot, &face_id) != HENKA_SUCCESS ||
            !sandbox3d_authoring_face_centroid(object, face_id, &centroid))
        {
            continue;
        }
        {
            const float score = henka_vec3_dot(centroid, local_axis);
            if ((maximum && score > extreme_score) ||
                (!maximum && score < extreme_score))
            {
                extreme_score = score;
            }
        }
    }
    if (extreme_score == (maximum ? -FLT_MAX : FLT_MAX))
    {
        henka_free(selected_ids);
        return HENKA_ERROR_UNKNOWN;
    }

    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        henka_vec3 centroid;
        float score;
        bool within_band;
        if (henka_authoring_mesh_get_face_id_at(
                object->mesh, face_slot, &face_id) != HENKA_SUCCESS ||
            !sandbox3d_authoring_face_centroid(object, face_id, &centroid))
        {
            continue;
        }
        score = henka_vec3_dot(centroid, local_axis);
        within_band = maximum
            ? score >= extreme_score - band_width
            : score <= extreme_score + band_width;
        if (within_band)
        {
            if (selected_count >= desc.max_faces)
            {
                henka_free(selected_ids);
                return HENKA_ERROR_LIMIT;
            }
            selected_ids[selected_count++] = (uint32_t)face_id;
        }
    }
    if (selected_count == 0U)
    {
        henka_free(selected_ids);
        return HENKA_ERROR_UNKNOWN;
    }

    result = sandbox3d_authoring_replace_current_selection(
        object, selected_ids, selected_count, selected_ids[0U]);
    henka_free(selected_ids);
    return result;
}

henka_result sandbox3d_authoring_object_delete_selected_faces(
    sandbox3d_authoring_object* object)
{
    henka_authoring_mesh* candidate = NULL;
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_delete_faces(
            candidate,
            (const henka_authoring_face_id*)selected_ids,
            selected_count,
            NULL);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, HENKA_AUTHORING_INVALID_ID);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_flip_selected_face(
    sandbox3d_authoring_object* object)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id selected_face;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
        object->mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_face = object->selected_face;
    if (selected_face == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_face(object->mesh, selected_face) == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_flip_face(candidate, selected_face);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, selected_face);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_set_selected_face_material_region(
    sandbox3d_authoring_object* object,
    uint32_t material_region)
{
    henka_authoring_mesh* candidate = NULL;
    henka_result result;

    if (object == NULL || henka_authoring_mesh_get_face(object->mesh, object->selected_face) == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_set_face_material_region(
            candidate, object->selected_face, material_region);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_set_selected_face_material_asset(
    sandbox3d_authoring_object* object,
    const henka_material_asset* material_asset)
{
    henka_asset_manager* assets;
    henka_asset_metadata metadata = {0};
    henka_authoring_material_slot slot = {HENKA_AUTHORING_INVALID_ID, NULL};
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_face* selected_face;
    const char* current_material_path = NULL;
    size_t slot_count;
    size_t index;
    uint32_t material_region;
    henka_authoring_material_slot_id current_slot = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot_id target_slot = HENKA_AUTHORING_INVALID_ID;
    bool target_slot_found = false;
    henka_result result;

    if (object == NULL || material_asset == NULL || object->engine == NULL ||
        object->mesh == NULL ||
        object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_face = henka_authoring_mesh_get_face(object->mesh, object->selected_face);
    if (selected_face == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    assets = henka_engine_get_asset_manager(object->engine);
    if (assets == NULL ||
        henka_assets_get_material_metadata(assets, material_asset, &metadata) != HENKA_SUCCESS ||
        !metadata.loaded || metadata.fallback || !metadata.reload_supported ||
        metadata.source_path == NULL || metadata.source_path[0] == '\0')
    {
        /* A mesh slot persists a source identity, not a borrowed runtime
         * pointer. Runtime-only and embedded materials cannot be reconstructed
         * after save/reopen, so reject them before candidate mutation. */
        return HENKA_ERROR_ASSET_SOURCE;
    }

    material_region = selected_face->material_region;
    result = henka_authoring_mesh_get_region_material_slot(
        object->mesh, material_region, &current_slot);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_get_material_slot_path(
            object->mesh, current_slot, &current_material_path);
    }
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (current_material_path != NULL &&
        strcmp(current_material_path, metadata.source_path) == 0)
    {
        return HENKA_SUCCESS;
    }

    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    slot_count = henka_authoring_mesh_get_material_slot_count(candidate);
    for (index = 0U; index < slot_count; ++index)
    {
        result = henka_authoring_mesh_get_material_slot_at(candidate, index, &slot);
        if (result != HENKA_SUCCESS)
        {
            break;
        }
        if (slot.material_asset_path != NULL &&
            strcmp(slot.material_asset_path, metadata.source_path) == 0)
        {
            target_slot = slot.id;
            target_slot_found = true;
            break;
        }
    }
    if (result == HENKA_SUCCESS && !target_slot_found)
    {
        result = henka_authoring_mesh_add_material_slot(
            candidate, metadata.source_path, &target_slot);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_set_region_material_slot(
            candidate, material_region, target_slot);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_set_selected_faces_material_region(
    sandbox3d_authoring_object* object,
    uint32_t material_region)
{
    henka_authoring_mesh* candidate = NULL;
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    size_t index;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        if (henka_authoring_mesh_get_face(
                object->mesh, (henka_authoring_face_id)selected_ids[index]) == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < selected_count; ++index)
    {
        result = henka_authoring_mesh_set_face_material_region(
            candidate, (henka_authoring_face_id)selected_ids[index], material_region);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_set_selected_faces_smoothing(
    sandbox3d_authoring_object* object,
    bool smooth)
{
    henka_authoring_mesh* candidate = NULL;
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    size_t index;
    bool changed = false;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            object->mesh, (henka_authoring_face_id)selected_ids[index]);
        if (face == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        changed = changed || face->smooth != smooth;
    }
    if (!changed)
    {
        return HENKA_SUCCESS;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < selected_count; ++index)
    {
        result = henka_authoring_mesh_set_face_smoothing(
            candidate, (henka_authoring_face_id)selected_ids[index], smooth);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_set_selected_edges_hard(
    sandbox3d_authoring_object* object,
    bool hard)
{
    henka_authoring_mesh* candidate = NULL;
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    size_t index;
    bool changed = false;
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            object->mesh, (henka_authoring_edge_id)selected_ids[index]);
        if (edge == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        changed = changed || edge->hard != hard;
    }
    if (!changed)
    {
        return HENKA_SUCCESS;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < selected_count; ++index)
    {
        result = henka_authoring_mesh_set_edge_hard(
            candidate, (henka_authoring_edge_id)selected_ids[index], hard);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_extrude_selected_faces(
    sandbox3d_authoring_object* object,
    float distance)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id* active_face_ids = NULL;
    const uint32_t* selected_ids;
    size_t selected_count = 0U;
    size_t bytes;
    size_t index;
    henka_authoring_modeling_report report = {0};
    henka_result result;

    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
        !isfinite(distance))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_ids = sandbox3d_authoring_selected_ids_const(object, &selected_count);
    if (selected_ids == NULL || selected_count == 0U ||
        selected_count > object->selected_face_slot_capacity)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(selected_count, sizeof(*active_face_ids), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    active_face_ids = henka_malloc(bytes);
    if (active_face_ids == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        if (henka_authoring_mesh_get_face(
                object->mesh, (henka_authoring_face_id)selected_ids[index]) == NULL)
        {
            henka_free(active_face_ids);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_extrude_face_region_with_caps(
            candidate,
            (const henka_authoring_face_id*)selected_ids,
            selected_count,
            distance,
            active_face_ids,
            selected_count,
            &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, active_face_ids[0U]);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_authoring_replace_current_selection(
                object, (const uint32_t*)active_face_ids, selected_count, active_face_ids[0U]);
        }
        if (result != HENKA_SUCCESS)
        {
            /* publish_candidate owns candidate only after success. */
            if (object->mesh != candidate) henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    henka_free(active_face_ids);
    return result;
}

henka_result sandbox3d_authoring_object_extrude_selected_face(
    sandbox3d_authoring_object* object,
    float distance)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;
    if (object == NULL || !isfinite(distance))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_extrude_face(
            candidate, object->selected_face, distance, &new_face_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, new_face_id);
        if (result == HENKA_SUCCESS)
        {
            object->selected_face = new_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_inset_selected_face(
    sandbox3d_authoring_object* object,
    float factor)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;
    if (object == NULL || !isfinite(factor))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_inset_face(
            candidate, object->selected_face, factor, &new_face_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, new_face_id);
        if (result == HENKA_SUCCESS)
        {
            object->selected_face = new_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_triangulate_selected_face(
    sandbox3d_authoring_object* object)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_modeling_report report;
    henka_result result;
    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
        object->mesh == NULL || object->selected_face == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_triangulate_face(
            candidate, object->selected_face, &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_bevel_selected_face(
    sandbox3d_authoring_object* object,
    float width)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;
    if (object == NULL || !isfinite(width))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_bevel_face(
            candidate, object->selected_face, width, &new_face_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, new_face_id);
        if (result == HENKA_SUCCESS)
        {
            object->selected_face = new_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

/* A single traversed quad strip has one cut point per path edge
 * and cut, plus one cross edge per face and cut. Open strips have one
 * more path edge than face; closed strips have equal counts. Reserve
 * only the privately owned candidate, preserving native bounded API. */
static henka_result sandbox3d_authoring_reserve_quad_strip_candidate(
    henka_authoring_mesh* candidate, size_t step_count, bool closed, size_t cut_count)
{
    if (!candidate || step_count == 0U || cut_count == 0U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(candidate);
    henka_authoring_mesh_desc minimum = henka_authoring_mesh_get_desc(candidate);
    size_t path_edges = step_count, added_vertices, added_faces, added_edges;
    if ((!closed && !henka_checked_size_add(path_edges, 1U, &path_edges)) ||
        !henka_checked_size_multiply(path_edges, cut_count, &added_vertices) ||
        !henka_checked_size_multiply(step_count, cut_count, &added_faces) ||
        !henka_checked_size_add(added_vertices, added_faces, &added_edges) ||
        !henka_checked_size_add(counts.vertices, added_vertices, &minimum.max_vertices) ||
        !henka_checked_size_add(counts.edges, added_edges, &minimum.max_edges) ||
        !henka_checked_size_add(counts.faces, added_faces, &minimum.max_faces))
        return HENKA_ERROR_LIMIT;
    return henka_authoring_mesh_reserve(candidate, &minimum);
}

static henka_result sandbox3d_authoring_build_loop_cut_candidate(
    sandbox3d_authoring_object* object,
    float factor,
    henka_authoring_mesh** out_candidate,
    henka_authoring_face_id* out_new_face_id)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_face* face;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id start_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id primary_cut_edge_id = HENKA_AUTHORING_INVALID_ID;
    bool closed = false;
    size_t best_strip_length = 0U;
    bool best_strip_closed = false;
    size_t corner;
    henka_result result;
    if (out_candidate != NULL)
    {
        *out_candidate = NULL;
    }
    if (out_new_face_id != NULL)
    {
        *out_new_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (object == NULL || out_candidate == NULL || out_new_face_id == NULL ||
        !isfinite(factor) || factor <= 0.0f || factor >= 1.0f ||
        object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
        object->selected_face == HENKA_AUTHORING_INVALID_ID || object->mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face = henka_authoring_mesh_get_face(object->mesh, object->selected_face);
    if (face == NULL || face->edges == NULL || face->corner_count != 4U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            object->mesh, face->edges[corner]);
        if (edge != NULL && edge->face_count > 0U && edge->face_count <= 2U)
        {
            size_t strip_length = 0U;
            bool strip_closed = false;
            if (henka_authoring_topology_walk_quad_strip(
                object->mesh, edge->id, NULL, 0U,
                &strip_length, &strip_closed) == HENKA_SUCCESS &&
                (start_edge_id == HENKA_AUTHORING_INVALID_ID ||
                    (strip_closed && !best_strip_closed) ||
                    (strip_closed == best_strip_closed &&
                        (strip_length > best_strip_length ||
                            (strip_length == best_strip_length && edge->id < start_edge_id)))))
            {
                start_edge_id = edge->id;
                best_strip_length = strip_length;
                best_strip_closed = strip_closed;
            }
        }
    }
    if (start_edge_id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_reserve_quad_strip_candidate(
            candidate, best_strip_length, best_strip_closed, 1U);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_loop_cut_quad_strip(
            candidate, start_edge_id, factor, &new_face_id,
            &primary_cut_edge_id, &closed, NULL);
    }
    if (result == HENKA_SUCCESS)
    {
        *out_candidate = candidate;
        *out_new_face_id = new_face_id;
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

static henka_result sandbox3d_authoring_build_loop_cut_quad_strip_multi_candidate(
    sandbox3d_authoring_object* object,
    size_t cut_count,
    henka_authoring_mesh** out_candidate,
    henka_authoring_face_id* out_last_face_id,
    bool* out_closed);

static henka_result sandbox3d_authoring_build_loop_cut_multi_candidate(
    sandbox3d_authoring_object* object,
    size_t cut_count,
    henka_authoring_mesh** out_candidate,
    henka_authoring_face_id* out_last_face_id)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_face* face;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    size_t corner;
    henka_result result;

    if (out_candidate != NULL)
    {
        *out_candidate = NULL;
    }
    if (out_last_face_id != NULL)
    {
        *out_last_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (object == NULL || out_candidate == NULL || out_last_face_id == NULL ||
        cut_count == 0U || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
        object->selected_face == HENKA_AUTHORING_INVALID_ID || object->mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face = henka_authoring_mesh_get_face(object->mesh, object->selected_face);
    if (face == NULL || face->edges == NULL || face->corner_count != 4U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            object->mesh, face->edges[corner]);
        if (edge == NULL || edge->face_count != 1U || edge->faces[0] != face->id)
        {
            bool closed = false;
            return sandbox3d_authoring_build_loop_cut_quad_strip_multi_candidate(
                object, cut_count, out_candidate, out_last_face_id, &closed);
        }
    }
    /* Isolated quad cuts have exact admission deltas: two vertices,
     * three edges and one face per cut. Grow only the privately owned
     * candidate; preview, publication and history keep their existing
     * transactional boundary. The bounded native operation remains intact. */
    const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(object->mesh);
    henka_authoring_mesh_desc minimum = henka_authoring_mesh_get_desc(object->mesh);
    size_t added_vertices;
    size_t added_edges;
    if (!henka_checked_size_multiply(cut_count, 2U, &added_vertices) ||
        !henka_checked_size_multiply(cut_count, 3U, &added_edges) ||
        !henka_checked_size_add(counts.vertices, added_vertices, &minimum.max_vertices) ||
        !henka_checked_size_add(counts.edges, added_edges, &minimum.max_edges) ||
        !henka_checked_size_add(counts.faces, cut_count, &minimum.max_faces))
    {
        return HENKA_ERROR_LIMIT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_reserve(candidate, &minimum);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_loop_cut_face_multi(
            candidate, face->id, 0U, cut_count, &last_face_id, NULL);
    }
    if (result == HENKA_SUCCESS)
    {
        *out_candidate = candidate;
        *out_last_face_id = last_face_id;
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

static henka_result sandbox3d_authoring_build_loop_cut_selected_faces_candidate(
    sandbox3d_authoring_object* object,
    float factor,
    henka_authoring_mesh** out_candidate,
    henka_authoring_face_id* out_first_new_face_id)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id* face_ids = NULL;
    henka_authoring_face_id* new_face_ids = NULL;
    size_t selected_count;
    size_t bytes;
    size_t result_count = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_candidate != NULL) *out_candidate = NULL;
    if (out_first_new_face_id != NULL)
        *out_first_new_face_id = HENKA_AUTHORING_INVALID_ID;
    if (object == NULL || out_candidate == NULL || out_first_new_face_id == NULL ||
        object->mesh == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
        !isfinite(factor) || factor <= 0.0f || factor >= 1.0f)
    {
        return result;
    }
    selected_count = object->selected_face_count;
    if (selected_count < 2U ||
        !henka_checked_size_multiply(selected_count, sizeof(*face_ids), &bytes))
    {
        return selected_count < 2U ? HENKA_ERROR_INVALID_ARGUMENT : HENKA_ERROR_LIMIT;
    }
    face_ids = (henka_authoring_face_id*)henka_malloc(bytes);
    new_face_ids = (henka_authoring_face_id*)henka_malloc(bytes);
    if (face_ids == NULL || new_face_ids == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        uint32_t selected_id = 0U;
        if (sandbox3d_authoring_object_get_selected_component_at(
                object, index, &selected_id) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        face_ids[index] = (henka_authoring_face_id)selected_id;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    result = henka_authoring_mesh_loop_cut_faces(
        candidate, face_ids, selected_count, 0U, factor, new_face_ids,
        selected_count, &result_count, NULL);
    if (result == HENKA_SUCCESS && result_count == selected_count)
    {
        *out_candidate = candidate;
        *out_first_new_face_id = new_face_ids[0U];
        candidate = NULL;
    }
    else if (result == HENKA_SUCCESS)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(new_face_ids);
    henka_free(face_ids);
    return result;
}

static henka_result sandbox3d_authoring_find_quad_strip_start_edge(
    const sandbox3d_authoring_object* object,
    henka_authoring_face_id face_id,
    henka_authoring_edge_id* out_start_edge_id)
{
    const henka_authoring_face* face;
    henka_authoring_edge_id start_edge_id = HENKA_AUTHORING_INVALID_ID;
    size_t best_step_count = 0U;
    size_t corner;

    if (out_start_edge_id != NULL)
    {
        *out_start_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (object == NULL || out_start_edge_id == NULL || object->mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face = henka_authoring_mesh_get_face(object->mesh, face_id);
    if (face == NULL || face->corner_count != 4U || face->edges == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_authoring_edge_id edge_id = face->edges[corner];
        size_t step_count = 0U;
        bool closed = false;
        if (henka_authoring_mesh_get_edge(object->mesh, edge_id) == NULL ||
            henka_authoring_topology_walk_quad_strip(
                object->mesh, edge_id, NULL, 0U, &step_count, &closed) != HENKA_SUCCESS)
        {
            continue;
        }
        if (start_edge_id == HENKA_AUTHORING_INVALID_ID ||
            step_count > best_step_count ||
            (step_count == best_step_count && edge_id < start_edge_id))
        {
            start_edge_id = edge_id;
            best_step_count = step_count;
        }
    }
    if (start_edge_id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_start_edge_id = start_edge_id;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_build_loop_cut_selected_quad_strips_multi_candidate(
    sandbox3d_authoring_object* object,
    size_t cut_count,
    henka_authoring_mesh** out_candidate,
    henka_authoring_face_id* out_last_face_id)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_edge_id* start_edge_ids = NULL;
    henka_authoring_face_id* last_face_ids = NULL;
    henka_authoring_edge_id* primary_edge_ids = NULL;
    bool* closed = NULL;
    size_t selected_count;
    size_t bytes;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_candidate != NULL) *out_candidate = NULL;
    if (out_last_face_id != NULL) *out_last_face_id = HENKA_AUTHORING_INVALID_ID;
    if (object == NULL || out_candidate == NULL || out_last_face_id == NULL ||
        object->mesh == NULL || cut_count == 0U ||
        object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    selected_count = sandbox3d_authoring_object_get_selected_component_count(object);
    if (selected_count < 2U || selected_count > SIZE_MAX / sizeof(*start_edge_ids) ||
        !henka_checked_size_multiply(selected_count, sizeof(*start_edge_ids), &bytes))
    {
        return selected_count < 2U ? HENKA_ERROR_INVALID_ARGUMENT : HENKA_ERROR_LIMIT;
    }
    start_edge_ids = (henka_authoring_edge_id*)henka_malloc(bytes);
    last_face_ids = (henka_authoring_face_id*)henka_malloc(bytes);
    primary_edge_ids = (henka_authoring_edge_id*)henka_malloc(bytes);
    closed = (bool*)henka_calloc(selected_count, sizeof(*closed));
    if (start_edge_ids == NULL || last_face_ids == NULL ||
        primary_edge_ids == NULL || closed == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < selected_count; ++index)
    {
        uint32_t selected_id = 0U;
        if (sandbox3d_authoring_object_get_selected_component_at(
                object, index, &selected_id) != HENKA_SUCCESS ||
            sandbox3d_authoring_find_quad_strip_start_edge(
                object, (henka_authoring_face_id)selected_id, &start_edge_ids[index]) !=
                HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    result = henka_authoring_mesh_loop_cut_quad_strips_multi(
        candidate, start_edge_ids, selected_count, cut_count,
        last_face_ids, primary_edge_ids, closed, NULL);
    if (result == HENKA_SUCCESS)
    {
        *out_candidate = candidate;
        *out_last_face_id = last_face_ids[selected_count - 1U];
        candidate = NULL;
    }

cleanup:
    henka_free(closed);
    henka_free(primary_edge_ids);
    henka_free(last_face_ids);
    henka_free(start_edge_ids);
    henka_authoring_mesh_destroy(candidate);
    return result;
}

static henka_result sandbox3d_authoring_build_loop_cut_quad_strip_multi_candidate(
    sandbox3d_authoring_object* object,
    size_t cut_count,
    henka_authoring_mesh** out_candidate,
    henka_authoring_face_id* out_last_face_id,
    bool* out_closed)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_face* face;
    henka_authoring_edge_id start_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id primary_cut_edge_id = HENKA_AUTHORING_INVALID_ID;
    size_t best_step_count = 0U;
    bool best_closed = false;
    henka_result result;
    size_t corner;

    if (out_candidate != NULL) *out_candidate = NULL;
    if (out_last_face_id != NULL) *out_last_face_id = HENKA_AUTHORING_INVALID_ID;
    if (out_closed != NULL) *out_closed = false;
    if (object == NULL || out_candidate == NULL || out_last_face_id == NULL ||
        out_closed == NULL || cut_count == 0U ||
        object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
        object->selected_face == HENKA_AUTHORING_INVALID_ID || object->mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face = henka_authoring_mesh_get_face(object->mesh, object->selected_face);
    if (face == NULL || face->edges == NULL || face->corner_count != 4U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_authoring_edge_id edge_id = face->edges[corner];
        size_t candidate_step_count = 0U;
        bool candidate_closed = false;
        if (henka_authoring_mesh_get_edge(object->mesh, edge_id) == NULL ||
            henka_authoring_topology_walk_quad_strip(
                object->mesh, edge_id, NULL, 0U,
                &candidate_step_count, &candidate_closed) != HENKA_SUCCESS)
        {
            continue;
        }
        if (start_edge_id == HENKA_AUTHORING_INVALID_ID ||
            candidate_step_count > best_step_count ||
            (candidate_step_count == best_step_count && edge_id < start_edge_id))
        {
            start_edge_id = edge_id;
            best_step_count = candidate_step_count;
            best_closed = candidate_closed;
        }
    }
    if (start_edge_id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_reserve_quad_strip_candidate(
            candidate, best_step_count, best_closed, cut_count);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_loop_cut_quad_strip_multi(
            candidate, start_edge_id, cut_count, out_last_face_id,
            &primary_cut_edge_id, out_closed, NULL);
    }
    if (result == HENKA_SUCCESS)
    {
        *out_candidate = candidate;
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_preview_loop_cut_selected_face_at_factor(
    sandbox3d_authoring_object* object,
    float factor)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = sandbox3d_authoring_build_loop_cut_candidate(
        object, factor, &candidate, &new_face_id);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_object_preview_candidate(object, candidate);
        if (result == HENKA_SUCCESS)
        {
            object->preview_selected_face = new_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_preview_loop_cut_selected_faces_at_factor(
    sandbox3d_authoring_object* object,
    float factor)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id first_new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = sandbox3d_authoring_build_loop_cut_selected_faces_candidate(
        object, factor, &candidate, &first_new_face_id);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_object_preview_candidate(object, candidate);
        if (result == HENKA_SUCCESS)
        {
            object->preview_selected_face = first_new_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_preview_loop_cut_selected_face_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = sandbox3d_authoring_build_loop_cut_multi_candidate(
        object, cut_count, &candidate, &last_face_id);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_object_preview_candidate(object, candidate);
        if (result == HENKA_SUCCESS)
        {
            object->preview_selected_face = last_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_preview_loop_cut_selected_quad_strip_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    bool closed = false;
    henka_result result = sandbox3d_authoring_build_loop_cut_quad_strip_multi_candidate(
        object, cut_count, &candidate, &last_face_id, &closed);
    (void)closed;
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_object_preview_candidate(object, candidate);
        if (result == HENKA_SUCCESS)
        {
            object->preview_selected_face = last_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_preview_loop_cut_selected_quad_strips_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result =
        sandbox3d_authoring_build_loop_cut_selected_quad_strips_multi_candidate(
            object, cut_count, &candidate, &last_face_id);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_object_preview_candidate(object, candidate);
        if (result == HENKA_SUCCESS)
        {
            object->preview_selected_face = last_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_loop_cut_selected_face_at_factor(
    sandbox3d_authoring_object* object,
    float factor)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = sandbox3d_authoring_build_loop_cut_candidate(
        object, factor, &candidate, &new_face_id);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, new_face_id);
        if (result == HENKA_SUCCESS)
        {
            object->selected_face = new_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_loop_cut_selected_faces_at_factor(
    sandbox3d_authoring_object* object,
    float factor)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id first_new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = sandbox3d_authoring_build_loop_cut_selected_faces_candidate(
        object, factor, &candidate, &first_new_face_id);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, first_new_face_id);
        if (result == HENKA_SUCCESS)
        {
            object->selected_face = first_new_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_loop_cut_selected_face_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = sandbox3d_authoring_build_loop_cut_multi_candidate(
        object, cut_count, &candidate, &last_face_id);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, last_face_id);
        if (result == HENKA_SUCCESS)
        {
            object->selected_face = last_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_loop_cut_selected_quad_strip_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    bool closed = false;
    henka_result result = sandbox3d_authoring_build_loop_cut_quad_strip_multi_candidate(
        object, cut_count, &candidate, &last_face_id, &closed);
    (void)closed;
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, last_face_id);
        if (result == HENKA_SUCCESS)
        {
            object->selected_face = last_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_loop_cut_selected_quad_strips_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result =
        sandbox3d_authoring_build_loop_cut_selected_quad_strips_multi_candidate(
            object, cut_count, &candidate, &last_face_id);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, last_face_id);
        if (result == HENKA_SUCCESS)
        {
            object->selected_face = last_face_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    return result;
}

henka_result sandbox3d_authoring_object_loop_cut_selected_face(
    sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_object_loop_cut_selected_face_at_factor(
        object,
        0.5f);
}

henka_result sandbox3d_authoring_object_subdivide_selected_face(
    sandbox3d_authoring_object* object)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_vertex_id center_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;
    if (object == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_subdivide_face(
            candidate, object->selected_face, &center_vertex_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result == HENKA_SUCCESS)
        {
            (void)center_vertex_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_poke_selected_face(
    sandbox3d_authoring_object* object)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_vertex_id center_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report;
    henka_result result;
    if (object == NULL || object->selection_mode != SANDBOX3D_AUTHORING_SELECTION_FACE ||
        object->mesh == NULL || object->selected_face == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_poke_face(
            candidate, object->selected_face, &center_vertex_id, &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result == HENKA_SUCCESS)
        {
            (void)center_vertex_id;
        }
        else
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_project_selected_face_uv(
    sandbox3d_authoring_object* object,
    henka_authoring_uv_projection_axis axis)
{
    henka_authoring_mesh* candidate = NULL;
    henka_result result;
    if (object == NULL || axis > HENKA_AUTHORING_UV_PROJECT_Z)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_project_face_uv(
            candidate, object->selected_face, axis);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_pack_selected_face_uv(
    sandbox3d_authoring_object* object,
    float padding)
{
    henka_authoring_mesh* candidate = NULL;
    henka_result result;
    if (object == NULL || !isfinite(padding))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_pack_face_uv(
            candidate, object->selected_face, padding);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_candidate(
            object, candidate, true, object->selected_face);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(candidate);
        }
    }
    else
    {
        henka_authoring_mesh_destroy(candidate);
    }
    return result;
}

henka_result sandbox3d_authoring_object_save_source(
    const sandbox3d_authoring_object* object,
    const char* path)
{
    if (object == NULL || path == NULL || path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    {
        char* source_path_copy = NULL;
        henka_result result = sandbox3d_authoring_copy_source_path(path, &source_path_copy);
        if (result == HENKA_SUCCESS) result = henka_authoring_mesh_save_file(object->mesh, path);
        if (result == HENKA_SUCCESS)
        {
            sandbox3d_authoring_object* mutable = (sandbox3d_authoring_object*)object;
            henka_free(mutable->source_path);
            mutable->source_path = source_path_copy;
            source_path_copy = NULL;
        }
        henka_free(source_path_copy);
        return result;
    }
}

henka_result sandbox3d_authoring_object_save_obj(
    const sandbox3d_authoring_object* object,
    const char* path)
{
    if (object == NULL || path == NULL || path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_authoring_mesh_save_obj(object->mesh, path);
}

henka_result sandbox3d_authoring_object_reload_source(
    sandbox3d_authoring_object* object,
    const char* path)
{
    henka_authoring_mesh* candidate = NULL;
    char* source_path_copy = NULL;
    henka_result result;
    if (object == NULL || path == NULL || path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->preview_active || object->preview_is_skin || sandbox3d_authoring_object_has_weight_edit(object))
        return HENKA_ERROR_INVALID_STATE;
    result = sandbox3d_authoring_copy_source_path(path, &source_path_copy);
    if (result == HENKA_SUCCESS) result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_load_file(candidate, path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_replace_loaded_source(object, candidate, NULL, false, NULL, NULL);
    }
    if (result == HENKA_SUCCESS)
    {
        candidate = NULL;
        henka_free(object->source_path);
        object->source_path = source_path_copy;
        source_path_copy = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(source_path_copy);
    return result;
}

sandbox3d_paint* sandbox3d_authoring_paint(sandbox3d_authoring_object* object)
{
    return object ? &object->paint : NULL;
}

/* The project file is the sole publication authority. The source name is a
 * generation prefix, not a mutable file shared with the previous project.
 * Retired generations are deliberately retained: other project manifests or
 * explicit source consumers may still own references. */
static henka_result sandbox3d_authoring_project_generation(
    const char* source_path, char** out_generation)
{
    static uint64_t next_token = 0U;
    if (!source_path || !*source_path || !out_generation) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_generation = NULL;
    const size_t length = strlen(source_path);
    /* suffix ".g" + 16 hex digits + ".hams" + NUL */
    if (length > HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES - 24U) return HENKA_ERROR_LIMIT;
    const size_t size = length + 24U;
    char* generation = henka_malloc(size);
    if (!generation) return HENKA_ERROR_OUT_OF_MEMORY;
    while (next_token != UINT64_MAX)
    {
        bool exists = false, regular = false;
        const int written = snprintf(generation, size, "%s.g%016llx.hams",
            source_path, (unsigned long long)++next_token);
        if (written < 0 || (size_t)written >= size)
        { henka_free(generation); return HENKA_ERROR_LIMIT; }
        const henka_result r = sandbox3d_project_path_get_file_state(generation, &exists, &regular);
        if (r != HENKA_SUCCESS) { henka_free(generation); return r; }
        if (!exists) { *out_generation = generation; return HENKA_SUCCESS; }
    }
    henka_free(generation);
    return HENKA_ERROR_LIMIT;
}

/* Project material, transform and provenance keys are owned by the
 * enclosing document. Isolate the exact scene codec in its own namespace. */
static henka_result sandbox3d_project_editable_settings(
    const henka_settings* from,henka_settings* to,bool writing)
{
    static const char prefix[]="editable.";
    for (size_t i=0;i<henka_settings_get_entry_count(from);++i)
    {
        const char *key=NULL,*value=NULL;
        henka_result r=henka_settings_get_entry_at(from,i,&key,&value);
        if (r!=HENKA_SUCCESS) return r;
        if (writing)
        {
            char name[128];
            const int n=snprintf(name,sizeof(name),"%s%s",prefix,key);
            if (n<0 || (size_t)n>=sizeof(name)) return HENKA_ERROR_LIMIT;
            r=henka_settings_set_string(to,name,value);
        }
        else if (!strncmp(key,prefix,sizeof(prefix)-1U))
            r=henka_settings_set_string(to,key+sizeof(prefix)-1U,value);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_write_editable_project(
    const sandbox3d_authoring_object* object,henka_settings* settings)
{
    bool slots=false;
    henka_result r=sandbox3d_checkpoint_animation_state(object,&slots);
    if (r!=HENKA_SUCCESS) return r;
    if (!object->rig.count && !slots && !object->skin_binding)
    {
        r=henka_settings_set_int(settings,"project.version",object->paint.extra || object->paint.base_hidden?4:3);
        if (r==HENKA_SUCCESS) r=henka_authoring_modifier_recipe_write_settings(
            &object->modifier_recipe,settings,"project.modifiers");
        if (r==HENKA_SUCCESS) r=sandbox3d_paint_write(&object->paint,settings);
        return r;
    }
    henka_settings* nested=NULL;
    r=sandbox3d_scene_metadata_encode_rig(&object->modifier_recipe,&object->paint,NULL,NULL,NULL,&object->rig,&nested);
    if (r==HENKA_SUCCESS) r=sandbox3d_scene_metadata_attach_binding(nested,object->skin_binding);
    if (r==HENKA_SUCCESS) r=sandbox3d_scene_metadata_attach_clips(
        nested,object->animation_clips,object->animation_slot_count,object->animation_slot);
    if(r==HENKA_SUCCESS && object->startup_clip_enabled)r=sandbox3d_scene_metadata_attach_startup_clip(
        nested,object->animation_clips,object->animation_slot_count,object->startup_clip_slot,object->startup_clip_mode);
    if (r==HENKA_SUCCESS && object->gait.fade_ms)
    {
        sandbox3d_gait_profile gait=object->gait;
        r=sandbox3d_gait_metadata(nested,NULL,&gait,object->animation_clips,object->animation_slot_count,
            object->startup_clip_slot,object->startup_clip_mode);
    }
    if (r==HENKA_SUCCESS) r=henka_settings_set_int(settings,"project.version",5);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_editable_settings(nested,settings,true);
    henka_settings_destroy(nested);
    return r;
}

henka_result sandbox3d_authoring_object_save_project_with_metadata(
    const sandbox3d_authoring_object* object,
    const char* project_path,
    const char* source_path,
    henka_settings* settings)
{
    char* generation = NULL;
    sandbox3d_project_file_identity generation_identity = {0};
    bool generation_owned = false;
    henka_transform transform;
    henka_result result;

    if (object == NULL || settings == NULL || project_path == NULL || project_path[0] == '\0' ||
        source_path == NULL || source_path[0] == '\0' ||
        henka_scene_get_entity_transform(object->scene, object->entity, &transform) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_project_path_validate_distinct_destinations(project_path, source_path);
    if (result == HENKA_SUCCESS) result = sandbox3d_authoring_project_generation(source_path, &generation);
    if (result == HENKA_SUCCESS) result = sandbox3d_project_path_validate_distinct_destinations(project_path, generation);
    if (result == HENKA_SUCCESS) result = sandbox3d_write_editable_project(object,settings);
    if (result == HENKA_SUCCESS) result = henka_settings_set_string(settings, "project.source_path", generation);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.position.x", transform.position.x);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.position.y", transform.position.y);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.position.z", transform.position.z);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.rotation.x", transform.rotation.x);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.rotation.y", transform.rotation.y);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.rotation.z", transform.rotation.z);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.rotation.w", transform.rotation.w);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.scale.x", transform.scale.x);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.scale.y", transform.scale.y);
    if (result == HENKA_SUCCESS) result = henka_settings_set_float(settings, "transform.scale.z", transform.scale.z);
    if (result == HENKA_SUCCESS) result = henka_settings_set_bool(
        settings, "entity.visible", henka_scene_is_entity_visible(object->scene, object->entity));
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_save_file_new(object->mesh, generation);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_path_get_file_identity(generation, &generation_identity);
            generation_owned = result == HENKA_SUCCESS;
        }
    }
    if (result == HENKA_SUCCESS) result = henka_settings_save_file(settings, project_path);
    if (result == HENKA_SUCCESS)
    {
        /* No allocation or other fallible work after manifest publication. */
        sandbox3d_authoring_object* mutable = (sandbox3d_authoring_object*)object;
        henka_free(mutable->source_path);
        mutable->source_path = generation;
        generation = NULL;
    }
    else if (generation_owned)
    {
        const henka_result cleanup = sandbox3d_project_path_remove_file_if_identity_matches(
            generation, &generation_identity);
        if (cleanup != HENKA_SUCCESS) HENKA_LOG_WARN("Unpublished authoring generation retained after cleanup refusal.");
    }
    henka_free(generation);
    return result;
}

henka_result sandbox3d_authoring_object_save_project(
    const sandbox3d_authoring_object* object, const char* project_path, const char* source_path)
{
    henka_settings* settings = NULL;
    henka_result result = henka_settings_create(&settings);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_object_save_project_with_metadata(object, project_path, source_path, settings);
    henka_settings_destroy(settings);
    return result;
}

static henka_result sandbox3d_authoring_load_project(
    sandbox3d_authoring_object* object,
    const char* project_path,
    const char* material_root,
    const henka_material_asset* material_asset,
    const henka_material* material)
{
    henka_settings* settings = NULL;
    henka_authoring_mesh* candidate = NULL;
    char* source_path_copy = NULL;
    henka_transform transform;
    const char* source_path;
    bool visible = false;
    int version;
    henka_result result;

    if (object == NULL || project_path == NULL || project_path[0] == '\0' ||
        ((material_asset == NULL) != (material == NULL)))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->preview_active || object->preview_is_skin ||
        sandbox3d_authoring_object_has_weight_edit(object))
        return HENKA_ERROR_INVALID_STATE;
    result = henka_settings_create(&settings);
    if (result == HENKA_SUCCESS) result = henka_settings_load_file(settings, project_path);
    version = result == HENKA_SUCCESS ? henka_settings_get_int(settings, "project.version", 0) : 0;
    henka_authoring_modifier_recipe restored={0};
    if (version>=2 && version<=4) result=henka_authoring_modifier_recipe_read_settings(settings,"project.modifiers",&restored);
    sandbox3d_paint texture={0};
    if (result==HENKA_SUCCESS && (version==2 || version==3)) result=sandbox3d_tile_read(&texture.image,settings);
    if (result==HENKA_SUCCESS && version==4) result=sandbox3d_paint_read(&texture,settings);
    source_path = result == HENKA_SUCCESS ? henka_settings_get_string(settings, "project.source_path", NULL) : NULL;
    if (result == HENKA_SUCCESS && ((version < 1 || version > 5) || source_path == NULL || source_path[0] == '\0'))
        result = HENKA_ERROR_UNKNOWN;
    transform = henka_transform_identity();
    if (result == HENKA_SUCCESS)
    {
        transform.position.x = henka_settings_get_float(settings, "transform.position.x", NAN);
        transform.position.y = henka_settings_get_float(settings, "transform.position.y", NAN);
        transform.position.z = henka_settings_get_float(settings, "transform.position.z", NAN);
        transform.rotation.x = henka_settings_get_float(settings, "transform.rotation.x", NAN);
        transform.rotation.y = henka_settings_get_float(settings, "transform.rotation.y", NAN);
        transform.rotation.z = henka_settings_get_float(settings, "transform.rotation.z", NAN);
        transform.rotation.w = henka_settings_get_float(settings, "transform.rotation.w", NAN);
        transform.scale.x = henka_settings_get_float(settings, "transform.scale.x", NAN);
        transform.scale.y = henka_settings_get_float(settings, "transform.scale.y", NAN);
        transform.scale.z = henka_settings_get_float(settings, "transform.scale.z", NAN);
        if (!henka_settings_try_get_bool(settings, "entity.visible", &visible))
            result = HENKA_ERROR_ASSET_SOURCE;
        if (!sandbox3d_authoring_finite_vec3(transform.position) ||
            !sandbox3d_authoring_finite_vec3(transform.scale) ||
            !isfinite(transform.rotation.x) || !isfinite(transform.rotation.y) ||
            !isfinite(transform.rotation.z) || !isfinite(transform.rotation.w) ||
            transform.scale.x == 0.0f || transform.scale.y == 0.0f || transform.scale.z == 0.0f)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    if (result == HENKA_SUCCESS) result = sandbox3d_authoring_copy_source_path(source_path, &source_path_copy);
    if (result == HENKA_SUCCESS) result = henka_authoring_mesh_clone(object->mesh, &candidate);
    if (result == HENKA_SUCCESS) result = henka_authoring_mesh_load_file(candidate, source_path);
    sandbox3d_native_scene_metadata decoded={0};
    if (result==HENKA_SUCCESS && version==5)
    {
        henka_settings* nested=NULL;
        result=henka_settings_create(&nested);
        if (result==HENKA_SUCCESS) result=sandbox3d_project_editable_settings(settings,nested,false);
        if (result==HENKA_SUCCESS) result=sandbox3d_scene_metadata_decode_mesh(nested,candidate,&decoded);
        if (result==HENKA_SUCCESS && (decoded.definition || decoded.applied || !decoded.clips))
            result=HENKA_ERROR_ASSET_SOURCE;
        henka_settings_destroy(nested);
    }
    if (result == HENKA_SUCCESS && material_root != NULL)
        result = sandbox3d_prepare_native_slot_materials(object->engine, material_root, candidate);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_replace_loaded_source(object, candidate, &transform, visible, material_asset, material);
    if (result == HENKA_SUCCESS)
    {
        candidate = NULL; /* ownership transferred exactly once */
        henka_free(object->source_path);
        object->source_path = source_path_copy;
        source_path_copy = NULL;
        if (version==5) sandbox3d_take_editable_metadata(object,&decoded);
        else
        {
            object->modifier_recipe=restored;
            sandbox3d_paint_destroy(&object->paint);
            object->paint = texture;
        }
    }
    else sandbox3d_paint_destroy(&texture);
    sandbox3d_scene_metadata_destroy(&decoded);
    henka_authoring_mesh_destroy(candidate);
    henka_free(source_path_copy);
    henka_settings_destroy(settings);
    return result;
}

henka_result sandbox3d_authoring_object_load_project_with_material(
    sandbox3d_authoring_object* object, const char* project_path,
    const henka_material_asset* material_asset, const henka_material* material)
{
    return sandbox3d_authoring_load_project(object, project_path, NULL, material_asset, material);
}

henka_result sandbox3d_authoring_object_load_project_with_material_root(
    sandbox3d_authoring_object* object, const char* project_path, const char* material_root,
    const henka_material_asset* material_asset, const henka_material* material)
{
    if (material_root == NULL || material_root[0] == '\0') return HENKA_ERROR_INVALID_ARGUMENT;
    return sandbox3d_authoring_load_project(object, project_path, material_root, material_asset, material);
}

henka_result sandbox3d_authoring_object_load_project(
    sandbox3d_authoring_object* object, const char* project_path)
{
    return sandbox3d_authoring_object_load_project_with_material(object, project_path, NULL, NULL);
}

const char* sandbox3d_authoring_object_get_source_path(
    const sandbox3d_authoring_object* object)
{
    return object != NULL && object->source_path != NULL ? object->source_path : "";
}

typedef struct sandbox3d_history_destination
{
    sandbox3d_authoring_object* object;
    size_t cursor;
} sandbox3d_history_destination;

static henka_result sandbox3d_authoring_publish_history(void* context, henka_authoring_mesh* candidate)
{
    const sandbox3d_history_destination* destination = context;
    sandbox3d_authoring_object* object = destination->object;
    /* Only the selection buffers are independently owned until publication.
     * All other borrowed state must stay untouched on failure. */
    sandbox3d_authoring_object staged = *object;
    henka_result result = sandbox3d_authoring_build_selection_for_mesh(object, &staged, candidate);
    if (result != HENKA_SUCCESS) return result;

    staged.mesh = candidate;
    staged.selection_history_cursor = destination->cursor;
    result = sandbox3d_authoring_restore_selection_history(&staged);
    staged.mesh = object->mesh;
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_publish_prepared_candidate(
            &staged, candidate, false, staged.selection_history_count != 0U, staged.selected_face);
    }
    if (result != HENKA_SUCCESS)
    {
        sandbox3d_authoring_release_selection_buffers(&staged);
        return result;
    }
    sandbox3d_authoring_release_selection_buffers(object);
    *object = staged;
    if (object->selection_history && destination->cursor < object->selection_history_count)
        object->selection_history[destination->cursor] = object->selected_face;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_authoring_history_move(
    sandbox3d_authoring_object* object, bool undo)
{
    if (!object) return HENKA_ERROR_INVALID_ARGUMENT;
    if (sandbox3d_authoring_object_has_weight_edit(object)) return HENKA_ERROR_INVALID_STATE;
    sandbox3d_history_destination destination = { object, object->selection_history_cursor };
    if (undo && destination.cursor > 0U) --destination.cursor;
    else if (!undo && destination.cursor + 1U < object->selection_history_count) ++destination.cursor;
    return henka_authoring_mesh_history_publish(object->history, object->mesh, undo,
        sandbox3d_authoring_publish_history, &destination);
}

henka_result sandbox3d_authoring_object_undo(sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_history_move(object, true);
}

henka_result sandbox3d_authoring_object_redo(sandbox3d_authoring_object* object)
{
    return sandbox3d_authoring_history_move(object, false);
}

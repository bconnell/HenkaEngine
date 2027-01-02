#include "henka_internal.h"
#include "../sprite2d_texture_contract.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <henka/log.h>
#include <henka/memory.h>

struct henka_engine_ui_font_resource_update
{
    henka_engine* owner;
    henka_ui_font_context_scale_update* ui_update;
    henka_renderer_ui_font_resource_update* renderer_update;
};

static char* henka_duplicate_string(const char* value)
{
    char* copy;
    size_t length;

    if (value == NULL)
    {
        return NULL;
    }

    length = strlen(value);
    copy = henka_malloc(length + 1U);
    if (copy == NULL)
    {
        return NULL;
    }

    memcpy(copy, value, length + 1U);
    return copy;
}

static bool henka_copy_environment_value(
    const char* name,
    char* out_value,
    size_t out_value_capacity)
{
    if (name == NULL || out_value == NULL || out_value_capacity == 0U)
    {
        return false;
    }
    out_value[0] = '\0';
#if defined(_WIN32)
    {
        char* value = NULL;
        size_t value_length = 0U;
        if (_dupenv_s(&value, &value_length, name) != 0 || value == NULL)
        {
            free(value);
            return false;
        }
        /* _dupenv_s reports the allocated length including the terminator. */
        if (value_length <= 1U || value_length > out_value_capacity)
        {
            free(value);
            return false;
        }
        memcpy(out_value, value, value_length);
        free(value);
        return true;
    }
#else
    {
        const char* value = getenv(name);
        size_t value_length;
        if (value == NULL)
        {
            return false;
        }
        value_length = strlen(value);
        if (value_length == 0U || value_length >= out_value_capacity)
        {
            return false;
        }
        memcpy(out_value, value, value_length + 1U);
        return true;
    }
#endif
}

static bool henka_file_exists(const char* path)
{
    FILE* file;

    if (path == NULL || path[0] == '\0')
    {
        return false;
    }

#if defined(_WIN32)
    file = NULL;
    if (fopen_s(&file, path, "r") != 0 || file == NULL)
    {
        return false;
    }
#else
    file = fopen(path, "r");
    if (file == NULL)
    {
        return false;
    }
#endif

    fclose(file);
    return true;
}

static bool henka_action_name_equals(const char* left, const char* right)
{
    if (left == NULL || right == NULL)
    {
        return false;
    }

    while (*left != '\0' || *right != '\0')
    {
        while (*left == ' ' || *left == '_' || *left == '-')
        {
            ++left;
        }

        while (*right == ' ' || *right == '_' || *right == '-')
        {
            ++right;
        }

        if (tolower((unsigned char)*left) != tolower((unsigned char)*right))
        {
            return false;
        }

        if (*left == '\0' || *right == '\0')
        {
            return *left == *right;
        }

        ++left;
        ++right;
    }

    return true;
}

static char* henka_engine_resolve_base_path(const char* configured_path, const char* default_suffix)
{
    char* resolved_path;

    if (configured_path != NULL && configured_path[0] != '\0')
    {
        return henka_duplicate_string(configured_path);
    }

    resolved_path = henka_platform_get_base_path_copy();
    if (resolved_path == NULL)
    {
        return NULL;
    }

    if (default_suffix == NULL || default_suffix[0] == '\0')
    {
        return resolved_path;
    }

    {
        char* joined_path;
        henka_result result;

        result = henka_path_resolve(resolved_path, default_suffix, &joined_path);
        henka_free(resolved_path);
        if (result != HENKA_SUCCESS)
        {
            return NULL;
        }

        return joined_path;
    }
}

static bool henka_engine_config_is_valid(const henka_engine_config* config)
{
    if (config == NULL)
    {
        return false;
    }

    if (config->application_name == NULL || config->application_name[0] == '\0')
    {
        return false;
    }

    if (!isfinite(config->texture_residency_work_budget_milliseconds) ||
        config->texture_residency_work_budget_milliseconds < 0.0)
    {
        return false;
    }

    if (config->window_width <= 0 || config->window_height <= 0)
    {
        return false;
    }

    return true;
}

static const char* henka_input_action_default_name(henka_input_action action)
{
    switch (action)
    {
        case HENKA_INPUT_ACTION_MOVE_FORWARD:
            return "Move Forward";
        case HENKA_INPUT_ACTION_MOVE_BACK:
            return "Move Back";
        case HENKA_INPUT_ACTION_MOVE_LEFT:
            return "Move Left";
        case HENKA_INPUT_ACTION_MOVE_RIGHT:
            return "Move Right";
        case HENKA_INPUT_ACTION_MOVE_UP:
            return "Move Up";
        case HENKA_INPUT_ACTION_MOVE_DOWN:
            return "Move Down";
        case HENKA_INPUT_ACTION_INTERACT:
            return "Interact";
        case HENKA_INPUT_ACTION_OPEN_PANELS:
            return "Open Panels";
        case HENKA_INPUT_ACTION_CHANGE_LAYOUT:
            return "Change Layout";
        case HENKA_INPUT_ACTION_TOGGLE_MOUSE_CAPTURE:
            return "Toggle Mouse Capture";
        case HENKA_INPUT_ACTION_SELECT_TOOL:
            return "Select Tool";
        case HENKA_INPUT_ACTION_MOVE_TOOL:
            return "Move Tool";
        case HENKA_INPUT_ACTION_ROTATE_TOOL:
            return "Rotate Tool";
        case HENKA_INPUT_ACTION_SCALE_TOOL:
            return "Scale Tool";
        case HENKA_INPUT_ACTION_CONSTRAIN_X:
            return "Constrain X";
        case HENKA_INPUT_ACTION_CONSTRAIN_Y:
            return "Constrain Y";
        case HENKA_INPUT_ACTION_CONSTRAIN_Z:
            return "Constrain Z";
        case HENKA_INPUT_ACTION_CONFIRM_TRANSFORM:
            return "Confirm Transform";
        case HENKA_INPUT_ACTION_CANCEL_TRANSFORM:
            return "Cancel Transform";
        case HENKA_INPUT_ACTION_SNAP_MODIFIER:
            return "Snap Modifier";
        case HENKA_INPUT_ACTION_FINE_ADJUSTMENT_MODIFIER:
            return "Fine Adjustment Modifier";
        case HENKA_INPUT_ACTION_UNKNOWN:
        default:
            return "Unknown";
    }
}

static void henka_engine_initialize_action_bindings(henka_engine* engine)
{
    size_t index;

    memset(engine->action_key_bindings, 0, sizeof(engine->action_key_bindings));
    memset(engine->action_mouse_bindings, 0, sizeof(engine->action_mouse_bindings));
    for (index = 0; index < HENKA_INPUT_ACTION_COUNT; ++index)
    {
        engine->action_key_bindings[index][0] = HENKA_KEY_UNKNOWN;
        engine->action_mouse_bindings[index][0] = HENKA_MOUSE_BUTTON_UNKNOWN;
    }

    engine->action_key_bindings[HENKA_INPUT_ACTION_MOVE_FORWARD][0] = HENKA_KEY_W;
    engine->action_key_bindings[HENKA_INPUT_ACTION_MOVE_BACK][0] = HENKA_KEY_S;
    engine->action_key_bindings[HENKA_INPUT_ACTION_MOVE_LEFT][0] = HENKA_KEY_A;
    engine->action_key_bindings[HENKA_INPUT_ACTION_MOVE_RIGHT][0] = HENKA_KEY_D;
    engine->action_key_bindings[HENKA_INPUT_ACTION_MOVE_UP][0] = HENKA_KEY_E;
    engine->action_key_bindings[HENKA_INPUT_ACTION_MOVE_DOWN][0] = HENKA_KEY_Q;
    engine->action_key_bindings[HENKA_INPUT_ACTION_INTERACT][0] = HENKA_KEY_F;
    engine->action_key_bindings[HENKA_INPUT_ACTION_OPEN_PANELS][0] = HENKA_KEY_F4;
    engine->action_key_bindings[HENKA_INPUT_ACTION_CHANGE_LAYOUT][0] = HENKA_KEY_F5;
    engine->action_key_bindings[HENKA_INPUT_ACTION_TOGGLE_MOUSE_CAPTURE][0] = HENKA_KEY_TAB;
    engine->action_mouse_bindings[HENKA_INPUT_ACTION_TOGGLE_MOUSE_CAPTURE][0] = HENKA_MOUSE_BUTTON_RIGHT;
    engine->action_key_bindings[HENKA_INPUT_ACTION_MOVE_TOOL][0] = HENKA_KEY_M;
    engine->action_key_bindings[HENKA_INPUT_ACTION_MOVE_TOOL][1] = HENKA_KEY_G;
    engine->action_key_bindings[HENKA_INPUT_ACTION_ROTATE_TOOL][0] = HENKA_KEY_R;
    engine->action_key_bindings[HENKA_INPUT_ACTION_SCALE_TOOL][0] = HENKA_KEY_S;
    engine->action_key_bindings[HENKA_INPUT_ACTION_CONSTRAIN_X][0] = HENKA_KEY_X;
    engine->action_key_bindings[HENKA_INPUT_ACTION_CONSTRAIN_Y][0] = HENKA_KEY_Y;
    engine->action_key_bindings[HENKA_INPUT_ACTION_CONSTRAIN_Z][0] = HENKA_KEY_Z;
    engine->action_key_bindings[HENKA_INPUT_ACTION_CONFIRM_TRANSFORM][0] = HENKA_KEY_ENTER;
    engine->action_mouse_bindings[HENKA_INPUT_ACTION_CONFIRM_TRANSFORM][0] = HENKA_MOUSE_BUTTON_LEFT;
    engine->action_key_bindings[HENKA_INPUT_ACTION_CANCEL_TRANSFORM][0] = HENKA_KEY_ESCAPE;
    engine->action_mouse_bindings[HENKA_INPUT_ACTION_CANCEL_TRANSFORM][0] = HENKA_MOUSE_BUTTON_RIGHT;
    engine->action_key_bindings[HENKA_INPUT_ACTION_SNAP_MODIFIER][0] = HENKA_KEY_LEFT_CTRL;
    engine->action_key_bindings[HENKA_INPUT_ACTION_SNAP_MODIFIER][1] = HENKA_KEY_RIGHT_CTRL;
    engine->action_key_bindings[HENKA_INPUT_ACTION_FINE_ADJUSTMENT_MODIFIER][0] = HENKA_KEY_LEFT_SHIFT;
    engine->action_key_bindings[HENKA_INPUT_ACTION_FINE_ADJUSTMENT_MODIFIER][1] = HENKA_KEY_RIGHT_SHIFT;
}

static henka_package_mode henka_engine_resolve_package_mode(const henka_engine* engine)
{
    char* marker_path;
    henka_package_mode package_mode;

    if (engine == NULL)
    {
        return HENKA_PACKAGE_MODE_DEVELOPMENT;
    }

    if (engine->config.package_mode != HENKA_PACKAGE_MODE_AUTO)
    {
        return engine->config.package_mode;
    }

    marker_path = NULL;
    package_mode = HENKA_PACKAGE_MODE_DEVELOPMENT;
    if (henka_path_resolve(engine->asset_base_path, "PACKAGE_INFO.txt", &marker_path) == HENKA_SUCCESS)
    {
        if (henka_file_exists(marker_path))
        {
            package_mode = HENKA_PACKAGE_MODE_PACKAGED;
        }

        henka_free(marker_path);
    }

    return package_mode;
}

static void henka_input_reset_frame_state(henka_input_state* input)
{
    size_t index;

    for (index = 0; index < HENKA_KEY_COUNT; ++index)
    {
        input->keys_pressed[index] = false;
        input->keys_released[index] = false;
    }

    for (index = 0; index < HENKA_MOUSE_BUTTON_COUNT; ++index)
    {
        input->mouse_buttons_pressed[index] = false;
        input->mouse_buttons_released[index] = false;
    }

    input->mouse_delta.x = 0.0f;
    input->mouse_delta.y = 0.0f;
    input->mouse_wheel_delta.x = 0.0f;
    input->mouse_wheel_delta.y = 0.0f;
    input->pinch.began = false;
    input->pinch.ended = false;
    input->pinch.logarithmic_scale = 0.0f;
    input->gamepad.buttons_pressed = 0U;
    input->gamepad.buttons_released = 0U;
    input->text_input_size = 0U;
    input->text_input[0] = '\0';
    input->text_input_overflowed = false;
    input->close_requested = false;
}

static void henka_engine_handle_resize(henka_engine* engine, const henka_platform_frame_state* frame_state)
{
    if (engine == NULL || frame_state == NULL || !frame_state->resized)
    {
        return;
    }

    henka_renderer_resize_viewport(engine->renderer, frame_state->framebuffer_width, frame_state->framebuffer_height);

    if (engine->active_scene != NULL && engine->active_scene->has_camera && frame_state->framebuffer_height > 0)
    {
        henka_viewport viewport;

        viewport = henka_renderer_get_scene_viewport(engine->renderer);
        henka_camera_set_aspect_ratio(
            &engine->active_scene->camera,
            henka_viewport_get_aspect_ratio(viewport));
    }
}

static henka_tool_window_slot* henka_engine_find_tool_window_slot(henka_engine* engine, henka_window_id window_id)
{
    size_t index;

    if (engine == NULL || window_id == HENKA_INVALID_WINDOW_ID)
    {
        return NULL;
    }

    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        if (engine->tool_windows[index].id == window_id)
        {
            return &engine->tool_windows[index];
        }
    }

    return NULL;
}

static void henka_engine_close_requested_tool_windows(henka_engine* engine)
{
    size_t index;

    if (engine == NULL)
    {
        return;
    }

    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        henka_tool_window_state state;

        if (engine->tool_windows[index].id == HENKA_INVALID_WINDOW_ID ||
            !henka_platform_get_tool_window_state(engine->platform, engine->tool_windows[index].id, &state) ||
            !state.close_requested)
        {
            continue;
        }

        henka_engine_close_tool_window(engine, engine->tool_windows[index].id);
    }
}

henka_result henka_engine_begin_run_transition(henka_engine* engine)
{
    if (engine == NULL ||
        engine->run_state != HENKA_ENGINE_RUN_STATE_CREATED)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    engine->exit_requested = false;
    engine->run_state = HENKA_ENGINE_RUN_STATE_INITIALIZING;
    return HENKA_SUCCESS;
}

void henka_engine_finish_run_transition(henka_engine* engine)
{
    if (engine == NULL)
    {
        return;
    }

    if (engine->run_state == HENKA_ENGINE_RUN_STATE_INITIALIZING ||
        engine->run_state == HENKA_ENGINE_RUN_STATE_RUNNING)
    {
        engine->run_state = HENKA_ENGINE_RUN_STATE_STOPPED;
    }
}

bool henka_engine_should_continue_run(const henka_engine* engine)
{
    return engine != NULL &&
        engine->run_state == HENKA_ENGINE_RUN_STATE_RUNNING &&
        !engine->exit_requested;
}

static bool henka_engine_close_request_approved(henka_engine* engine)
{
    return engine != NULL &&
        (engine->config.on_close_requested == NULL ||
         engine->config.on_close_requested(
             engine,
             engine->config.user_data));
}

static henka_result henka_engine_abort_render_frame(
    henka_engine* engine,
    henka_result primary_result,
    const char* stage)
{
    henka_result abort_result;
    henka_result residency_result;

    if (engine != NULL && engine->asset_manager != NULL)
    {
        residency_result = henka_assets_end_texture_residency_frame(
            engine->asset_manager);
        if (residency_result != HENKA_SUCCESS)
        {
            HENKA_LOG_WARN(
                "texture residency frame close failed after %s: %s",
                stage != NULL ? stage : "render failure",
                henka_result_to_string(residency_result));
        }
    }

    if (engine == NULL ||
        engine->renderer == NULL ||
        !engine->renderer->frame_active)
    {
        return primary_result;
    }

    abort_result = henka_renderer_abort_frame(engine->renderer);
    if (abort_result != HENKA_SUCCESS)
    {
        HENKA_LOG_ERROR(
            "renderer abort failed after %s: %s",
            stage != NULL ? stage : "render failure",
            henka_result_to_string(abort_result));
        if (primary_result == HENKA_SUCCESS)
        {
            return abort_result;
        }
    }

    return primary_result;
}

static bool henka_engine_is_ktx2_texture(
    const henka_asset_manager* manager,
    const henka_texture* texture)
{
    size_t index;
    const char* source_path;

    if (manager == NULL || texture == NULL)
        return false;
    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (manager->texture_entries[index].texture != texture)
            continue;
        source_path = manager->texture_entries[index].metadata.source_path;
        if (source_path == NULL)
            return false;
        return henka_asset_texture_path_is_ktx2(source_path);
    }
    return false;
}

static float henka_engine_visible_texture_projected_radius(
    const henka_engine* engine,
    const henka_scene_entity_record* entity,
    float distance)
{
    henka_viewport viewport;
    float radius = 1.0f;
    float projected_radius;
    float depth_distance;
    float facing;

    if (engine == NULL || engine->active_scene == NULL || entity == NULL ||
        engine->renderer == NULL || !isfinite(distance) || distance <= 0.0f)
        return 0.0f;
    if (entity->has_local_bounds)
    {
        const float scale_x = fabsf(entity->transform.scale.x);
        const float scale_y = fabsf(entity->transform.scale.y);
        const float scale_z = fabsf(entity->transform.scale.z);
        const float extent_x = entity->local_bounds.extents.x * scale_x;
        const float extent_y = entity->local_bounds.extents.y * scale_y;
        const float extent_z = entity->local_bounds.extents.z * scale_z;
        const float measured_radius = sqrtf(
            extent_x * extent_x + extent_y * extent_y + extent_z * extent_z);

        if (isfinite(measured_radius) && measured_radius > 0.0f)
            radius = measured_radius;
    }
    facing = henka_vec3_dot(
        henka_camera_get_forward(&engine->active_scene->camera),
        henka_vec3_normalize(henka_vec3_subtract(
            entity->transform.position,
            engine->active_scene->camera.position)));
    if (isfinite(facing) && facing <= 0.0f && distance > radius)
        return -1.0f;
    depth_distance = fmaxf(distance, radius * 0.5f);
    depth_distance = fmaxf(
        depth_distance,
        engine->active_scene->camera.near_plane);
    viewport = henka_renderer_get_scene_viewport(engine->renderer);
    if (viewport.height <= 0)
        return 0.0f;
    if (engine->active_scene->camera.projection_mode ==
        HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC)
    {
        if (!isfinite(engine->active_scene->camera.orthographic_height) ||
            engine->active_scene->camera.orthographic_height <= 0.0f)
            return 0.0f;
        projected_radius = radius * (float)viewport.height /
            engine->active_scene->camera.orthographic_height;
    }
    else
    {
        const float tangent = tanf(
            engine->active_scene->camera.field_of_view_radians * 0.5f);
        if (!isfinite(tangent) || tangent <= 0.0f)
            return 0.0f;
        projected_radius = radius * (float)viewport.height /
            (2.0f * depth_distance * tangent);
    }
    return isfinite(projected_radius) && projected_radius > 0.0f ?
        projected_radius : 0.0f;
}

static void henka_engine_queue_visible_texture_residency(
    henka_engine* engine)
{
    size_t entity_index;

    if (engine == NULL || engine->asset_manager == NULL || engine->active_scene == NULL)
        return;
    for (entity_index = 0U;
         entity_index < engine->active_scene->entity_capacity;
         ++entity_index)
    {
        const henka_scene_entity_record* entity = &engine->active_scene->entities[entity_index];
        henka_texture* textures[HENKA_MATERIAL_MAX_TEXTURE_DEPENDENCIES];
        uint32_t requested_mips;
        uint32_t request_priority;
        float distance;
        float projected_radius;
        size_t texture_index;
        size_t texture_count;

        if (!entity->active || !entity->visible)
            continue;
        distance = henka_vec3_length(henka_vec3_subtract(
            entity->transform.position,
            engine->active_scene->camera.position));
        projected_radius = henka_engine_visible_texture_projected_radius(
            engine,
            entity,
            distance);
        if (projected_radius < 0.0f)
            continue;
        if (projected_radius > 180.0f)
        {
            requested_mips = 4U;
            request_priority = 3U;
        }
        else if (projected_radius > 60.0f)
        {
            requested_mips = 3U;
            request_priority = 2U;
        }
        else
        {
            requested_mips = distance <= 12.0f ? 3U : 2U;
            request_priority = distance <= 12.0f ? 2U : 1U;
        }
        textures[0] = entity->material.base_color_texture;
        textures[1] = entity->material.normal_texture;
        textures[2] = entity->material.metallic_roughness_texture;
        textures[3] = entity->material.occlusion_texture;
        textures[4] = entity->material.emissive_texture;
        texture_count = 5U;
        if (entity->material.terrain_layers_enabled)
        {
            uint32_t layer_index;
            for (layer_index = 0U;
                 layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT;
                 ++layer_index)
            {
                const henka_material_layer* layer =
                    &entity->material.terrain_layers[layer_index];
                textures[texture_count++] = layer->base_color_texture;
                textures[texture_count++] = layer->normal_texture;
                textures[texture_count++] = layer->metallic_roughness_texture;
            }
        }
        for (texture_index = 0U; texture_index < texture_count; ++texture_index)
        {
            henka_texture_info info;
            uint32_t target_mips;
            float target_threshold;
            float target_hysteresis;
            uint32_t semantic_priority;
            (void)henka_assets_pin_texture_for_residency_frame(
                engine->asset_manager,
                textures[texture_index]);
            if (!henka_engine_is_ktx2_texture(engine->asset_manager, textures[texture_index]) ||
                henka_texture_get_info(textures[texture_index], &info) != HENKA_SUCCESS ||
                info.mip_count < requested_mips)
                continue;
            if (info.resident_mip_count == requested_mips)
                continue;
            target_mips = requested_mips;
            target_threshold = target_mips >= 4U || info.resident_mip_count >= 4U ?
                180.0f : 60.0f;
            target_hysteresis = target_threshold * 0.10f;
            if (info.resident_mip_count >= 2U &&
                ((target_mips > info.resident_mip_count &&
                    projected_radius < target_threshold + target_hysteresis) ||
                (target_mips < info.resident_mip_count &&
                    projected_radius > target_threshold - target_hysteresis)))
                target_mips = info.resident_mip_count;
            if (target_mips == info.resident_mip_count)
                continue;
            semantic_priority = texture_index < 5U
                ? (texture_index == 0U ? 2U :
                    (texture_index == 1U || texture_index == 2U ? 1U : 0U))
                : (((texture_index - 5U) % 3U) == 0U ? 2U : 1U);
            (void)henka_assets_queue_texture_residency_request_with_priority(
                engine->asset_manager,
                textures[texture_index],
                target_mips,
                request_priority + semantic_priority);
        }
    }
}

static henka_result henka_engine_validate_sprite2d_textures(henka_engine* engine,
    const henka_sprite2d_texture_binding* textures,size_t count,bool pin)
{
    if (!engine || !engine->renderer || count>HENKA_SPRITE2D_MAX_DRAWS || (count && !textures))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<count;++i)
    {
        henka_texture* texture=textures[i].texture;
        if (!textures[i].key || (i && textures[i-1U].key>=textures[i].key) ||
            !henka_sprite2d_texture_ready(engine->renderer,texture)) return HENKA_ERROR_INVALID_ARGUMENT;
        if (texture->asset_manager_owned)
        {
            henka_asset_metadata metadata;
            if (!engine->asset_manager || henka_assets_get_texture_metadata(engine->asset_manager,texture,&metadata)!=HENKA_SUCCESS ||
                !metadata.loaded || metadata.fallback) return HENKA_ERROR_ASSET_SOURCE;
        }
    }
    if (pin)
    {
        for (size_t i=0U;i<count;++i)
        {
            henka_texture* texture=textures[i].texture;
            if (texture->asset_manager_owned)
            {
                const henka_result result=henka_assets_pin_texture_for_residency_frame(engine->asset_manager,texture);
                if (result!=HENKA_SUCCESS) return result;
            }
        }
    }
    return HENKA_SUCCESS;
}

static henka_result henka_engine_render_frame(henka_engine* engine)
{
    henka_result result;
    size_t index;
    henka_sprite2d_submission sprite_frame;
    bool sprite_pending;

    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    sprite_pending = engine->sprite2d_pending;
    sprite_frame = engine->sprite2d_submission;
    engine->sprite2d_pending = false;
    engine->sprite2d_submission = (henka_sprite2d_submission){0};

    /* Begin the residency scope before renderer acquisition so a failed or
     * early frame cannot retain pins from the previous frame forever. */
    if (engine->asset_manager != NULL)
    {
        (void)henka_assets_begin_texture_residency_frame(
            engine->asset_manager,
            engine->time.frame_index);
    }

    result = henka_renderer_begin_frame(engine->renderer);
    if (result != HENKA_SUCCESS)
    {
        HENKA_LOG_ERROR(
            "renderer begin frame failed: %s",
            henka_result_to_string(result));
        if (engine->asset_manager != NULL)
        {
            (void)henka_assets_end_texture_residency_frame(
                engine->asset_manager);
        }
        return result;
    }

    henka_renderer_clear_frame(engine->renderer);

    /* Consume the borrowed atlas payload before queued residency work can
     * replace it. Pin managed atlases for the remainder of this frame.
     * Ordinary 3D submission still follows the existing residency service. */
    if (sprite_pending)
    {
        result = henka_engine_validate_sprite2d_textures(engine, sprite_frame.textures,
            sprite_frame.texture_count, true);
        if (result != HENKA_SUCCESS)
            return henka_engine_abort_render_frame(engine, result, "2D sprite texture validation");
        result = henka_opengl_renderer_draw_sprites2d(engine->renderer, &sprite_frame);
        if (result != HENKA_SUCCESS)
            return henka_engine_abort_render_frame(engine, result, "2D sprite drawing");
    }

    /*
     * Service residency work only while the renderer owns the active frame
     * context. The queue retains pending demand, while a measured time slice
     * determines how many request/trim transactions fit in this frame.
     * The default progression is synchronous, while the opt-in
     * Windows worker moves only source-file reads off the render thread;
     * validation and GPU replacement remain here. Individual failures remain
     * diagnostics rather than invalidating an otherwise healthy frame.
     */
    if (engine->asset_manager != NULL)
    {
        if (engine->active_scene != NULL)
        {
            size_t refreshed_materials = 0U;
            result = henka_assets_refresh_scene_material_bindings(
                engine->asset_manager,
                engine->active_scene,
                &refreshed_materials);
            if (result != HENKA_SUCCESS)
            {
                HENKA_LOG_WARN(
                    "scene material definition refresh failed: %s",
                    henka_result_to_string(result));
            }
        }
        henka_engine_queue_visible_texture_residency(engine);
        result = henka_assets_service_texture_residency(
            engine->asset_manager,
            engine->config.texture_residency_work_budget_milliseconds > 0.0 ?
                engine->config.texture_residency_work_budget_milliseconds : 2.0,
            NULL,
            NULL);
        if (result != HENKA_SUCCESS)
        {
            HENKA_LOG_WARN(
                "texture residency service failed: %s",
                henka_result_to_string(result));
        }
    }

    if (!sprite_pending && engine->active_scene != NULL)
    {
        result = henka_renderer_draw_scene(
            engine->renderer,
            engine->active_scene);
        if (result != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "renderer draw scene failed: %s",
                henka_result_to_string(result));
            return henka_engine_abort_render_frame(
                engine,
                result,
                "scene drawing");
        }
    }

    if (engine->active_ui != NULL)
    {
        result = henka_renderer_draw_ui(
            engine->renderer,
            engine->active_ui);
        if (result != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "renderer draw ui failed: %s",
                henka_result_to_string(result));
            return henka_engine_abort_render_frame(
                engine,
                result,
                "main-window UI drawing");
        }
    }

    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        if (engine->tool_windows[index].id == HENKA_INVALID_WINDOW_ID ||
            engine->tool_windows[index].ui_context == NULL)
        {
            continue;
        }

        result = henka_renderer_draw_tool_window_ui(
            engine->renderer,
            engine->tool_windows[index].id,
            engine->tool_windows[index].ui_context);
        if (result != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "renderer draw tool window ui failed: %s",
                henka_result_to_string(result));
            return henka_engine_abort_render_frame(
                engine,
                result,
                "detached-window UI drawing");
        }
    }

    result = henka_renderer_end_frame(engine->renderer);
    if (result != HENKA_SUCCESS)
    {
        HENKA_LOG_ERROR(
            "renderer end frame failed: %s",
            henka_result_to_string(result));
        return henka_engine_abort_render_frame(
            engine,
            result,
            "main-window presentation");
    }

    if (engine->asset_manager != NULL)
    {
        result = henka_assets_end_texture_residency_frame(
            engine->asset_manager);
        if (result != HENKA_SUCCESS)
        {
            HENKA_LOG_WARN(
                "texture residency frame close failed after presentation: %s",
                henka_result_to_string(result));
        }
    }

    return HENKA_SUCCESS;
}

henka_result henka_engine_create(
    const henka_engine_config* config,
    henka_engine** out_engine)
{
    henka_engine* engine;
    henka_platform_desc platform_desc;
    henka_result result;
    int framebuffer_height;
    int framebuffer_width;

    if (out_engine != NULL)
    {
        *out_engine = NULL;
    }

    if (!henka_engine_config_is_valid(config) || out_engine == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    engine = henka_calloc(1U, sizeof(*engine));
    if (engine == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    engine->application_name =
        henka_duplicate_string(config->application_name);
    if (engine->application_name == NULL)
    {
        henka_free(engine);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    engine->config = *config;
    engine->config.application_name = engine->application_name;
    engine->run_state = HENKA_ENGINE_RUN_STATE_CREATED;
    {
        char automation_owned[8];
        char automation_path[sizeof(engine->input.automation_input_path)];
        const bool ownership_requested =
            henka_copy_environment_value(
                "HENKA_AUTOMATION_INPUT_OWNED",
                automation_owned,
                sizeof(automation_owned)) &&
            strcmp(automation_owned, "1") == 0;
        const bool path_supplied = henka_copy_environment_value(
            "HENKA_AUTOMATION_INPUT_FILE",
            automation_path,
            sizeof(automation_path));

        if (ownership_requested &&
            (!path_supplied ||
             !henka_input_automation_begin(&engine->input, automation_path)))
        {
            HENKA_LOG_ERROR(
                "automation input ownership was requested but its bounded event stream could not be opened");
            henka_free(engine->application_name);
            henka_free(engine);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (ownership_requested)
        {
            HENKA_LOG_INFO("application-local automation input ownership enabled");
        }
    }
    henka_engine_initialize_action_bindings(engine);

    HENKA_LOG_INFO(
        "creating engine for '%s' (%dx%d, vsync=%s)",
        engine->config.application_name,
        engine->config.window_width,
        engine->config.window_height,
        engine->config.enable_vsync ? "on" : "off");

    platform_desc.application_name =
        engine->config.application_name;
    platform_desc.window_width = engine->config.window_width;
    platform_desc.window_height = engine->config.window_height;
    platform_desc.enable_vsync = engine->config.enable_vsync;
    platform_desc.window_start_hidden = engine->config.window_start_hidden;

    result = henka_platform_create(
        &platform_desc,
        &engine->platform);
    if (result != HENKA_SUCCESS)
    {
        HENKA_LOG_ERROR(
            "platform initialization failed: %s",
            henka_result_to_string(result));
        henka_free(engine->application_name);
        henka_free(engine);
        return result;
    }

    engine->asset_base_path = henka_engine_resolve_base_path(
        config->asset_base_path,
        NULL);
    if (engine->asset_base_path == NULL)
    {
        HENKA_LOG_ERROR("asset base path initialization failed");
        henka_platform_destroy(engine->platform);
        henka_free(engine->application_name);
        henka_free(engine);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    engine->config.asset_base_path = engine->asset_base_path;

    engine->user_data_base_path = henka_engine_resolve_base_path(
        config->user_data_base_path,
        "user");
    if (engine->user_data_base_path == NULL)
    {
        HENKA_LOG_ERROR("user data path initialization failed");
        henka_free(engine->asset_base_path);
        henka_platform_destroy(engine->platform);
        henka_free(engine->application_name);
        henka_free(engine);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    engine->config.user_data_base_path =
        engine->user_data_base_path;

    result = henka_renderer_create(
        engine->platform,
        engine->config.enable_vsync,
        &engine->renderer);
    if (result != HENKA_SUCCESS)
    {
        HENKA_LOG_ERROR(
            "renderer initialization failed: %s",
            henka_result_to_string(result));
        henka_free(engine->user_data_base_path);
        henka_free(engine->asset_base_path);
        henka_platform_destroy(engine->platform);
        henka_free(engine->application_name);
        henka_free(engine);
        return result;
    }

    result = henka_asset_manager_create(
        engine,
        &engine->asset_manager);
    if (result != HENKA_SUCCESS)
    {
        HENKA_LOG_ERROR(
            "asset manager initialization failed: %s",
            henka_result_to_string(result));
        henka_renderer_destroy(engine->renderer);
        henka_free(engine->user_data_base_path);
        henka_free(engine->asset_base_path);
        henka_platform_destroy(engine->platform);
        henka_free(engine->application_name);
        henka_free(engine);
        return result;
    }

    if (config->texture_residency_budget_bytes != 0U)
    {
        result = henka_assets_set_texture_residency_budget(
            engine->asset_manager,
            config->texture_residency_budget_bytes);
        if (result != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "texture residency budget initialization failed: %s",
                henka_result_to_string(result));
            henka_asset_manager_destroy(engine->asset_manager);
            henka_renderer_destroy(engine->renderer);
            henka_free(engine->user_data_base_path);
            henka_free(engine->asset_base_path);
            henka_platform_destroy(engine->platform);
            henka_free(engine->application_name);
            henka_free(engine);
            return result;
        }
    }

    henka_time_reset(&engine->time);

    if (henka_platform_get_framebuffer_size(
            engine->platform,
            &framebuffer_width,
            &framebuffer_height))
    {
        engine->renderer->framebuffer_width = framebuffer_width;
        engine->renderer->framebuffer_height = framebuffer_height;
        henka_renderer_set_scene_viewport(
            engine->renderer,
            (henka_viewport){0, 0, framebuffer_width, framebuffer_height});
    }

    engine->package_mode =
        henka_engine_resolve_package_mode(engine);

    HENKA_LOG_INFO("engine startup complete");

    *out_engine = engine;
    return HENKA_SUCCESS;
}

void henka_engine_destroy(henka_engine* engine)
{
    size_t index;

    if (engine == NULL)
    {
        return;
    }

    if (engine->destroying ||
        engine->run_state == HENKA_ENGINE_RUN_STATE_INITIALIZING ||
        engine->run_state == HENKA_ENGINE_RUN_STATE_RUNNING)
    {
        HENKA_LOG_ERROR(
            "engine destruction rejected during an active lifecycle");
        return;
    }

    engine->destroying = true;
    HENKA_LOG_INFO("shutting down engine");
    henka_input_automation_release(&engine->input);

    if (engine->shutdown_callback_pending &&
        engine->config.on_shutdown != NULL)
    {
        engine->shutdown_callback_pending = false;
        engine->config.on_shutdown(
            engine,
            engine->config.user_data);
    }

    if (engine->pending_ui_font_resource_update != NULL)
    {
        henka_engine_ui_font_resource_update_discard(
            engine, engine->pending_ui_font_resource_update);
    }

    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        if (engine->tool_windows[index].id !=
            HENKA_INVALID_WINDOW_ID)
        {
            henka_engine_close_tool_window(
                engine,
                engine->tool_windows[index].id);
        }
    }

    henka_asset_manager_destroy(engine->asset_manager);
    henka_renderer_destroy(engine->renderer);
    henka_platform_destroy(engine->platform);
    henka_free(engine->user_data_base_path);
    henka_free(engine->asset_base_path);
    henka_free(engine->application_name);
    henka_free(engine);
    henka_memory_report_leaks();
}

henka_result henka_engine_run(henka_engine* engine)
{
    henka_platform_frame_state frame_state;
    henka_result result;
    henka_result run_result;
    char automation_diagnostics_value[8];
    char automation_diagnostics_every_frame_value[8];
    bool automation_diagnostics_enabled;
    bool automation_diagnostics_every_frame;
    uint32_t automation_diagnostic_frame_report_count;
    uint32_t automation_diagnostic_frame_report_limit;

    result = henka_engine_begin_run_transition(engine);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    if (engine->config.on_initialize != NULL)
    {
        result = engine->config.on_initialize(
            engine,
            engine->config.user_data);
        if (result != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "engine initialize callback failed: %s",
                henka_result_to_string(result));
            henka_engine_finish_run_transition(engine);
            return result;
        }
    }

    engine->shutdown_callback_pending = true;
    engine->run_state = HENKA_ENGINE_RUN_STATE_RUNNING;
    run_result = HENKA_SUCCESS;
    automation_diagnostics_enabled =
        henka_copy_environment_value(
            "HENKA_AUTOMATION_DIAGNOSTICS",
            automation_diagnostics_value,
            sizeof(automation_diagnostics_value)) &&
        strcmp(automation_diagnostics_value, "1") == 0;
    automation_diagnostics_every_frame =
        henka_copy_environment_value(
            "HENKA_AUTOMATION_DIAGNOSTICS_EVERY_FRAME",
            automation_diagnostics_every_frame_value,
            sizeof(automation_diagnostics_every_frame_value)) &&
        strcmp(automation_diagnostics_every_frame_value, "1") == 0;
    automation_diagnostic_frame_report_count = 0U;
    automation_diagnostic_frame_report_limit =
        automation_diagnostics_every_frame ? 64U : 256U;
    HENKA_LOG_INFO("entering engine run loop");

    while (henka_engine_should_continue_run(engine))
    {
        bool report_automation_frame;
        uint64_t completed_automation_record = 0U;
        const uint64_t input_sequence_before_poll =
            engine->input.automation_input_record_sequence;
        henka_time_tick(&engine->time);
        report_automation_frame = automation_diagnostics_enabled &&
            automation_diagnostic_frame_report_count <
                automation_diagnostic_frame_report_limit &&
            (automation_diagnostics_every_frame ||
                engine->time.frame_index <= 5U ||
                engine->time.frame_index % 30U == 0U);
        if (report_automation_frame)
        {
            ++automation_diagnostic_frame_report_count;
            printf(
                "HENKA_AUTOMATION_DIAGNOSTIC frame seq=%llu phase=loop-begin records=%llu\n",
                (unsigned long long)engine->time.frame_index,
                (unsigned long long)engine->input.automation_input_record_sequence);
            fflush(stdout);
        }
        henka_input_reset_frame_state(&engine->input);

        result = henka_platform_poll_events(
            engine->platform,
            &engine->input,
            &frame_state);
        if (result != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "platform event polling failed: %s",
                henka_result_to_string(result));
            run_result = result;
            break;
        }

        if (automation_diagnostics_enabled &&
            engine->input.automation_input_record_available &&
            engine->input.automation_input_record_sequence != input_sequence_before_poll)
        {
            completed_automation_record =
                engine->input.automation_input_record_sequence;
        }

        if (report_automation_frame)
        {
            printf(
                "HENKA_AUTOMATION_DIAGNOSTIC frame seq=%llu phase=events-polled record_available=%u consumed_seq=%llu release_consumed=%u input_faulted=%u\n",
                (unsigned long long)engine->time.frame_index,
                engine->input.automation_input_record_available ? 1U : 0U,
                (unsigned long long)engine->input.automation_input_record_sequence,
                engine->input.automation_input_release_consumed ? 1U : 0U,
                engine->input.automation_input_faulted ? 1U : 0U);
            fflush(stdout);
        }

        if (frame_state.close_requested)
        {
            if (henka_engine_close_request_approved(engine))
            {
                henka_engine_request_exit(engine);
                break;
            }
        }

        henka_engine_handle_resize(engine, &frame_state);

        if (engine->config.on_update != NULL)
        {
            engine->config.on_update(
                engine,
                engine->time.delta_seconds,
                engine->config.user_data);
        }

        /* Give the application owner one update to observe and retire tool-window close requests. */
        henka_engine_close_requested_tool_windows(engine);

        if (report_automation_frame)
        {
            printf(
                "HENKA_AUTOMATION_DIAGNOSTIC frame seq=%llu phase=update-complete\n",
                (unsigned long long)engine->time.frame_index);
            fflush(stdout);
        }

        if (!henka_engine_should_continue_run(engine))
        {
            break;
        }

        if (henka_input_was_key_pressed(
                engine,
                HENKA_KEY_ESCAPE))
        {
            if (engine->active_ui != NULL &&
                henka_ui_is_visible(engine->active_ui))
            {
                henka_ui_set_visible(
                    engine->active_ui,
                    false);
                (void)henka_engine_set_mouse_capture(
                    engine,
                    false);
            }
            else if (henka_engine_is_mouse_captured(engine))
            {
                (void)henka_engine_set_mouse_capture(
                    engine,
                    false);
            }
            else
            {
                if (henka_engine_close_request_approved(engine))
                {
                    henka_engine_request_exit(engine);
                }
            }
        }

        if (!henka_engine_should_continue_run(engine))
        {
            break;
        }

        if (report_automation_frame)
        {
            printf(
                "HENKA_AUTOMATION_DIAGNOSTIC frame seq=%llu phase=render-begin\n",
                (unsigned long long)engine->time.frame_index);
            fflush(stdout);
        }
        result = henka_engine_render_frame(engine);
        if (result != HENKA_SUCCESS)
        {
            run_result = result;
            break;
        }
        /* A finite, input-specific real frame acknowledgement survives the
         * diagnostic heartbeat budget. A render failure or close before
         * render must never acknowledge the input's completed frame. */
        if (completed_automation_record != 0U)
        {
            printf(
                "HENKA_AUTOMATION_DIAGNOSTIC input_frame_complete record=%llu frame=%llu\n",
                (unsigned long long)completed_automation_record,
                (unsigned long long)engine->time.frame_index);
            fflush(stdout);
        }
        if (report_automation_frame)
        {
            printf(
                "HENKA_AUTOMATION_DIAGNOSTIC frame seq=%llu phase=render-complete\n",
                (unsigned long long)engine->time.frame_index);
            fflush(stdout);
        }
    }

    henka_engine_finish_run_transition(engine);
    HENKA_LOG_INFO("leaving engine run loop");
    return run_result;
}

void henka_engine_request_exit(henka_engine* engine)
{
    if (engine != NULL)
    {
        engine->exit_requested = true;
    }
}

henka_result henka_engine_submit_sprites2d(henka_engine* engine, const henka_sprite2d_submission* frame)
{
    if (engine == NULL || engine->destroying) return HENKA_ERROR_INVALID_ARGUMENT;
    if (frame == NULL)
    {
        engine->sprite2d_pending = false;
        engine->sprite2d_submission = (henka_sprite2d_submission){0};
        return HENKA_SUCCESS;
    }
    if (engine->sprite2d_pending) return HENKA_ERROR_INVALID_STATE;
    if (frame->draw_count > HENKA_SPRITE2D_MAX_DRAWS || frame->batch_count > frame->draw_count ||
        frame->texture_count > HENKA_SPRITE2D_MAX_DRAWS ||
        (frame->draw_count && (!frame->draws || !frame->batches)) ||
        (frame->texture_count && !frame->textures) ||
        (frame->lighting && henka_light2d_validate(frame->lighting)!=HENKA_SUCCESS))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_engine_validate_sprite2d_textures(engine,frame->textures,frame->texture_count,false);
    if (result!=HENKA_SUCCESS) return result;
    engine->sprite2d_submission = *frame;
    engine->sprite2d_pending = true;
    return HENKA_SUCCESS;
}


static const henka_texture* henka_engine_find_sprite_texture(
    const henka_sprite2d_texture_binding* bindings, size_t count, uint64_t key)
{
    size_t lo=0U, hi=count;
    while (lo<hi)
    {
        size_t mid=lo+(hi-lo)/2U;
        if (bindings[mid].key<key) lo=mid+1U;
        else hi=mid;
    }
    return lo<count && bindings[lo].key==key ? bindings[lo].texture : NULL;
}

static henka_result henka_engine_submit_sprite_items_checked(henka_engine* engine,
    const henka_camera* camera,henka_camera2d_viewport viewport,
    const henka_sprite2d_item* items,size_t count,henka_sprite2d_draw* draws,
    henka_sprite2d_batch* batches,size_t capacity,const henka_sprite2d_texture_binding* textures,
    size_t texture_count,const henka_light2d_frame* lighting)
{
    henka_sprite2d_submission frame={0};
    frame.camera=*camera;
    henka_result result;
    for (size_t i=0U;i<count;++i)
    {
        const henka_sprite2d_item* item=&items[i];
        const henka_texture* texture=henka_engine_find_sprite_texture(textures,texture_count,item->texture_key);
        henka_texture_info info;
        if (item->material_key>HENKA_SPRITE2D_MATERIAL_ADDITIVE || texture==NULL) return HENKA_ERROR_ASSET_SOURCE;
        result=henka_texture_get_info(texture,&info);
        if (result!=HENKA_SUCCESS) return result;
        if (info.width<=0 || info.height<=0 || !info.backend_ready ||
            (uint32_t)info.width!=item->region.texture_width ||
            (uint32_t)info.height!=item->region.texture_height ||
            info.descriptor.vertical_flip!=item->region.texture_vertically_flipped)
            return HENKA_ERROR_ASSET_SOURCE;
    }
    result=henka_sprite2d_prepare(&frame.camera,viewport,items,count,draws,batches,capacity,
        &frame.draw_count,&frame.batch_count);
    if (result!=HENKA_SUCCESS) return result;
    frame.draws=draws; frame.batches=batches; frame.textures=textures; frame.texture_count=texture_count;
    frame.lighting=lighting;
    return henka_engine_submit_sprites2d(engine,&frame);
}

bool henka_engine_sprites2d_pending(const henka_engine* engine)
{
    return engine && engine->sprite2d_pending;
}
henka_result henka_engine_submit_sprite_items2d_lit(henka_engine* engine,
    const henka_camera* camera,const henka_sprite2d_item* items,size_t count,
    henka_sprite2d_draw* draws,henka_sprite2d_batch* batches,size_t capacity,
    const henka_sprite2d_texture_binding* textures,size_t texture_count,const henka_light2d_frame* lighting)
{
    if (!engine || engine->destroying || !engine->renderer || !camera ||
        capacity>HENKA_SPRITE2D_MAX_DRAWS || count>HENKA_SPRITE2D_MAX_DRAWS ||
        texture_count>HENKA_SPRITE2D_MAX_DRAWS || (texture_count && !textures) ||
        (count && !items) || (capacity && (!draws || !batches))) return HENKA_ERROR_INVALID_ARGUMENT;
    if (engine->sprite2d_pending) return HENKA_ERROR_INVALID_STATE;
    if (count>capacity) return HENKA_ERROR_LIMIT;
    if (lighting && henka_light2d_validate(lighting)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_viewport target;
    henka_result result=henka_engine_get_scene_viewport(engine,&target);
    if (result!=HENKA_SUCCESS) return result;
    result=henka_engine_validate_sprite2d_textures(engine,textures,texture_count,false);
    if (result!=HENKA_SUCCESS) return result;
    return henka_engine_submit_sprite_items_checked(engine,camera,
        (henka_camera2d_viewport){target.width,target.height},items,count,draws,batches,
        capacity,textures,texture_count,lighting);
}

henka_result henka_engine_submit_sprite_items2d(henka_engine* engine,
    const henka_camera* camera,const henka_sprite2d_item* items,size_t count,
    henka_sprite2d_draw* draws,henka_sprite2d_batch* batches,size_t capacity,
    const henka_sprite2d_texture_binding* textures,size_t texture_count)
{
    return henka_engine_submit_sprite_items2d_lit(engine,camera,items,count,draws,batches,capacity,textures,texture_count,NULL);
}

henka_result henka_engine_submit_scene_and_items2d(henka_engine* engine,
    const henka_scene* scene,const henka_sprite2d_item* extra_items,size_t extra_count,
    henka_sprite2d_item* items,
    henka_sprite2d_draw* draws, henka_sprite2d_batch* batches, size_t capacity,
    const henka_sprite2d_texture_binding* textures, size_t texture_count,
    size_t* required_count)
{
    henka_sprite2d_submission frame={0};
    henka_camera2d_viewport viewport;
    henka_viewport target;
    size_t count;
    henka_result result;
    if (engine==NULL || engine->destroying || engine->renderer==NULL || scene==NULL ||
        required_count==NULL || capacity>HENKA_SPRITE2D_MAX_DRAWS ||
        extra_count>HENKA_SPRITE2D_MAX_DRAWS || (extra_count && !extra_items) ||
        texture_count>HENKA_SPRITE2D_MAX_DRAWS || (texture_count && textures==NULL) ||
        (capacity && (items==NULL || draws==NULL || batches==NULL)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (engine->sprite2d_pending) return HENKA_ERROR_INVALID_STATE;
    result=henka_scene_get_camera(scene,&frame.camera);
    if (result!=HENKA_SUCCESS) return result;
    result=henka_engine_get_scene_viewport(engine,&target);
    if (result!=HENKA_SUCCESS) return result;
    viewport=(henka_camera2d_viewport){target.width,target.height};
    result=henka_scene_collect_sprite2d(scene,NULL,0U,&count);
    if (result!=HENKA_SUCCESS) return result;
    *required_count=count+extra_count;
    if (count>capacity || extra_count>capacity-count) return HENKA_ERROR_LIMIT;

    result=henka_engine_validate_sprite2d_textures(engine,textures,texture_count,false);
    if (result!=HENKA_SUCCESS) return result;
    result=henka_scene_collect_sprite2d(scene,items,capacity,&count);
    if (result!=HENKA_SUCCESS) return result;
    if (extra_count) memcpy(items+count,extra_items,extra_count*sizeof(*items));
    return henka_engine_submit_sprite_items_checked(engine,&frame.camera,viewport,items,count+extra_count,
        draws,batches,capacity,textures,texture_count,NULL);
}

henka_result henka_engine_submit_scene_sprites2d(henka_engine* engine,
    const henka_scene* scene,henka_sprite2d_item* items,
    henka_sprite2d_draw* draws,henka_sprite2d_batch* batches,size_t capacity,
    const henka_sprite2d_texture_binding* textures,size_t texture_count,size_t* required_count)
{
    return henka_engine_submit_scene_and_items2d(engine,scene,NULL,0U,items,draws,batches,
        capacity,textures,texture_count,required_count);
}

henka_result henka_engine_set_scene(henka_engine* engine, henka_scene* scene)
{
    if (engine == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (engine->active_scene != scene && engine->asset_manager != NULL)
    {
        (void)henka_assets_end_texture_residency_frame(
            engine->asset_manager);
        (void)henka_assets_cancel_texture_residency_requests(
            engine->asset_manager, NULL);
    }
    engine->active_scene = scene;
    return HENKA_SUCCESS;
}

henka_result henka_engine_set_ui_context(henka_engine* engine, henka_ui_context* ui_context)
{
    if (engine == NULL || engine->pending_ui_font_resource_update != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    engine->active_ui = ui_context;
    return HENKA_SUCCESS;
}

henka_result henka_engine_ui_font_resource_update_prepare(
    henka_engine* engine,
    const henka_ui_font_context_scale_binding* bindings,
    size_t binding_count,
    uint16_t app_scale_percent,
    henka_engine_ui_font_resource_update** out_update)
{
    henka_renderer_ui_font_resource_binding renderer_bindings[
        HENKA_MAX_TOOL_WINDOWS + 1U];
    henka_engine_ui_font_resource_update* update;
    size_t expected_binding_count = 1U;
    size_t index;
    henka_result result;

    if (out_update != NULL)
    {
        *out_update = NULL;
    }
    if (engine == NULL || engine->destroying || engine->renderer == NULL ||
        engine->active_ui == NULL || bindings == NULL || out_update == NULL ||
        engine->pending_ui_font_resource_update != NULL ||
        binding_count == 0U || binding_count > HENKA_MAX_TOOL_WINDOWS + 1U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        if (engine->tool_windows[index].id != HENKA_INVALID_WINDOW_ID)
        {
            if (engine->tool_windows[index].ui_context == NULL)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            ++expected_binding_count;
        }
    }
    if (binding_count != expected_binding_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < binding_count; ++index)
    {
        const henka_ui_font_context_scale_binding* binding = &bindings[index];
        henka_window_id window_id = HENKA_INVALID_WINDOW_ID;
        size_t slot_index;
        size_t prior_index;
        bool found_context = binding->context == engine->active_ui;

        if (!found_context)
        {
            for (slot_index = 0U; slot_index < HENKA_MAX_TOOL_WINDOWS; ++slot_index)
            {
                if (engine->tool_windows[slot_index].id != HENKA_INVALID_WINDOW_ID &&
                    engine->tool_windows[slot_index].ui_context == binding->context)
                {
                    window_id = engine->tool_windows[slot_index].id;
                    found_context = true;
                    break;
                }
            }
        }
        if (!found_context || binding->context == NULL || binding->profile == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (prior_index = 0U; prior_index < index; ++prior_index)
        {
            if (bindings[prior_index].context == binding->context)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
        renderer_bindings[index] = (henka_renderer_ui_font_resource_binding){
            window_id,
            binding->context,
            binding->profile};
    }

    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        size_t binding_index;
        bool found = engine->tool_windows[index].id == HENKA_INVALID_WINDOW_ID;
        if (!found)
        {
            for (binding_index = 0U; binding_index < binding_count; ++binding_index)
            {
                if (bindings[binding_index].context ==
                    engine->tool_windows[index].ui_context)
                {
                    found = true;
                    break;
                }
            }
        }
        if (!found)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    {
        bool found_main = false;
        for (index = 0U; index < binding_count; ++index)
        {
            if (bindings[index].context == engine->active_ui)
            {
                found_main = true;
                break;
            }
        }
        if (!found_main)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    update = (henka_engine_ui_font_resource_update*)henka_calloc(
        1U, sizeof(*update));
    if (update == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    update->owner = engine;

    result = henka_ui_font_context_scale_update_prepare(
        bindings, binding_count, app_scale_percent, &update->ui_update);
    if (result != HENKA_SUCCESS)
    {
        goto fail;
    }
    result = henka_renderer_ui_font_resource_update_prepare(
        engine->renderer,
        renderer_bindings,
        binding_count,
        app_scale_percent,
        &update->renderer_update);
    if (result != HENKA_SUCCESS)
    {
        goto fail;
    }

    engine->pending_ui_font_resource_update = update;
    *out_update = update;
    return HENKA_SUCCESS;

fail:
    HENKA_LOG_ERROR(
        "engine UI font scale resource preparation failed: %s",
        henka_result_to_string(result));
    if (update->renderer_update != NULL)
    {
        henka_renderer_ui_font_resource_update_discard(
            engine->renderer, update->renderer_update);
    }
    henka_ui_font_context_scale_update_dispose(update->ui_update);
    henka_free(update);
    return result;
}

void henka_engine_ui_font_resource_update_publish(
    henka_engine* engine,
    henka_engine_ui_font_resource_update* update)
{
    if (engine == NULL || update == NULL || update->owner != engine ||
        engine->pending_ui_font_resource_update != update ||
        update->ui_update == NULL || update->renderer_update == NULL)
    {
        HENKA_LOG_ERROR("engine UI font resource publish received an invalid update");
        return;
    }

    henka_renderer_ui_font_resource_update_publish(
        engine->renderer, update->renderer_update);
    update->renderer_update = NULL;
    henka_ui_font_context_scale_update_publish(update->ui_update);
    update->ui_update = NULL;
    engine->pending_ui_font_resource_update = NULL;
    henka_free(update);
}

void henka_engine_ui_font_resource_update_discard(
    henka_engine* engine,
    henka_engine_ui_font_resource_update* update)
{
    if (engine == NULL || update == NULL || update->owner != engine ||
        engine->pending_ui_font_resource_update != update)
    {
        HENKA_LOG_ERROR("engine UI font resource discard received an invalid update");
        return;
    }

    henka_renderer_ui_font_resource_update_discard(
        engine->renderer, update->renderer_update);
    update->renderer_update = NULL;
    henka_ui_font_context_scale_update_dispose(update->ui_update);
    update->ui_update = NULL;
    engine->pending_ui_font_resource_update = NULL;
    henka_free(update);
}

henka_result henka_engine_open_tool_window(
    henka_engine* engine,
    const henka_tool_window_desc* desc,
    henka_ui_context* ui_context,
    henka_window_id* out_window_id)
{
    henka_window_id window_id;
    size_t index;
    henka_result result;

    if (out_window_id != NULL)
    {
        *out_window_id = HENKA_INVALID_WINDOW_ID;
    }

    if (engine == NULL || engine->pending_ui_font_resource_update != NULL ||
        desc == NULL ||
        ui_context == NULL ||
        out_window_id == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        if (engine->tool_windows[index].id ==
            HENKA_INVALID_WINDOW_ID)
        {
            break;
        }
    }
    if (index >= HENKA_MAX_TOOL_WINDOWS)
    {
        return HENKA_ERROR_PLATFORM;
    }

    result = henka_platform_create_tool_window(
        engine->platform,
        desc,
        &window_id);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_renderer_create_tool_window_target(
        engine->renderer,
        window_id);
    if (result != HENKA_SUCCESS)
    {
        henka_platform_set_multi_window_available(
            engine->platform,
            false);
        henka_platform_destroy_tool_window(
            engine->platform,
            window_id);
        return result;
    }

    henka_platform_set_multi_window_available(
        engine->platform,
        true);
    engine->tool_windows[index].id = window_id;
    engine->tool_windows[index].ui_context = ui_context;
    *out_window_id = window_id;
    return HENKA_SUCCESS;
}

henka_result henka_engine_close_tool_window(henka_engine* engine, henka_window_id window_id)
{
    henka_tool_window_slot* slot;

    if (engine == NULL || engine->pending_ui_font_resource_update != NULL ||
        window_id == HENKA_INVALID_WINDOW_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    slot = henka_engine_find_tool_window_slot(engine, window_id);
    if (slot == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    henka_renderer_destroy_tool_window_target(engine->renderer, window_id);
    henka_platform_destroy_tool_window(engine->platform, window_id);
    slot->id = HENKA_INVALID_WINDOW_ID;
    slot->ui_context = NULL;
    return HENKA_SUCCESS;
}

henka_result henka_engine_get_tool_window_state(
    const henka_engine* engine,
    henka_window_id window_id,
    henka_tool_window_state* out_state)
{
    if (out_state != NULL)
    {
        memset(out_state, 0, sizeof(*out_state));
    }

    if (engine == NULL ||
        out_state == NULL ||
        window_id == HENKA_INVALID_WINDOW_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!henka_platform_get_tool_window_state(
            engine->platform,
            window_id,
            out_state))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return HENKA_SUCCESS;
}

henka_result henka_engine_set_tool_window_position(
    henka_engine* engine,
    henka_window_id window_id,
    int position_x,
    int position_y)
{
    if (engine == NULL || window_id == HENKA_INVALID_WINDOW_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_platform_set_tool_window_position(
               engine->platform,
               window_id,
               position_x,
               position_y)
        ? HENKA_SUCCESS
        : HENKA_ERROR_PLATFORM;
}

const char* henka_window_event_route_to_string(henka_window_event_route route)
{
    switch (route)
    {
        case HENKA_WINDOW_EVENT_ROUTE_MAIN:
            return "Main";
        case HENKA_WINDOW_EVENT_ROUTE_TOOL:
            return "Tool";
        case HENKA_WINDOW_EVENT_ROUTE_UNKNOWN:
            return "Unknown";
        case HENKA_WINDOW_EVENT_ROUTE_NONE:
        default:
            return "None";
    }
}

henka_result henka_engine_set_vsync(henka_engine* engine, bool enabled)
{
    if (engine == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return henka_renderer_set_vsync(engine->renderer, enabled);
}

bool henka_engine_is_vsync_enabled(const henka_engine* engine)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return false;
    }

    return engine->renderer->vsync_enabled;
}

bool henka_viewport_shading_mode_is_valid(
    henka_viewport_shading_mode mode)
{
    return mode >= HENKA_VIEWPORT_SHADING_WIREFRAME &&
        mode < HENKA_VIEWPORT_SHADING_COUNT;
}

const char* henka_viewport_shading_mode_get_label(
    henka_viewport_shading_mode mode)
{
    switch (mode)
    {
        case HENKA_VIEWPORT_SHADING_WIREFRAME:
            return "Wireframe";
        case HENKA_VIEWPORT_SHADING_SOLID:
            return "Solid";
        case HENKA_VIEWPORT_SHADING_MATERIAL_PREVIEW:
            return "Material Preview";
        case HENKA_VIEWPORT_SHADING_RENDERED:
            return "Rendered";
        case HENKA_VIEWPORT_SHADING_COUNT:
        default:
            return "Unknown";
    }
}

const char* henka_viewport_shading_mode_get_setting_value(
    henka_viewport_shading_mode mode)
{
    switch (mode)
    {
        case HENKA_VIEWPORT_SHADING_WIREFRAME:
            return "wireframe";
        case HENKA_VIEWPORT_SHADING_SOLID:
            return "solid";
        case HENKA_VIEWPORT_SHADING_MATERIAL_PREVIEW:
            return "material_preview";
        case HENKA_VIEWPORT_SHADING_RENDERED:
            return "rendered";
        case HENKA_VIEWPORT_SHADING_COUNT:
        default:
            return "solid";
    }
}

henka_result henka_viewport_shading_mode_parse(
    const char* value,
    henka_viewport_shading_mode* out_mode)
{
    if (out_mode != NULL)
    {
        *out_mode = HENKA_VIEWPORT_SHADING_SOLID;
    }

    if (value == NULL || out_mode == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (strcmp(value, "wireframe") == 0)
    {
        *out_mode = HENKA_VIEWPORT_SHADING_WIREFRAME;
        return HENKA_SUCCESS;
    }
    if (strcmp(value, "solid") == 0)
    {
        *out_mode = HENKA_VIEWPORT_SHADING_SOLID;
        return HENKA_SUCCESS;
    }
    if (strcmp(value, "material_preview") == 0)
    {
        *out_mode = HENKA_VIEWPORT_SHADING_MATERIAL_PREVIEW;
        return HENKA_SUCCESS;
    }
    if (strcmp(value, "rendered") == 0)
    {
        *out_mode = HENKA_VIEWPORT_SHADING_RENDERED;
        return HENKA_SUCCESS;
    }

    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_engine_set_viewport_shading_mode(
    henka_engine* engine,
    henka_viewport_shading_mode mode)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return henka_renderer_set_viewport_shading_mode(
        engine->renderer,
        mode);
}

henka_viewport_shading_mode henka_engine_get_viewport_shading_mode(
    const henka_engine* engine)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_VIEWPORT_SHADING_SOLID;
    }

    return henka_renderer_get_viewport_shading_mode(
        engine->renderer);
}

henka_result henka_engine_set_ibl_diagnostic_mode(
    henka_engine* engine,
    henka_ibl_diagnostic_mode mode)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return henka_renderer_set_ibl_diagnostic_mode(engine->renderer, mode);
}

henka_ibl_diagnostic_mode henka_engine_get_ibl_diagnostic_mode(
    const henka_engine* engine)
{
    return engine == NULL || engine->renderer == NULL
        ? HENKA_IBL_DIAGNOSTIC_NONE
        : henka_renderer_get_ibl_diagnostic_mode(engine->renderer);
}

henka_result henka_engine_set_ibl_diagnostic_prefilter_lod(
    henka_engine* engine,
    float lod)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return henka_renderer_set_ibl_diagnostic_prefilter_lod(engine->renderer, lod);
}

float henka_engine_get_ibl_diagnostic_prefilter_lod(const henka_engine* engine)
{
    return engine == NULL || engine->renderer == NULL
        ? -1.0f
        : henka_renderer_get_ibl_diagnostic_prefilter_lod(engine->renderer);
}

henka_result henka_engine_set_viewport_exposure(henka_engine* engine, float exposure_stops)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_renderer_set_viewport_exposure(engine->renderer, exposure_stops);
}

float henka_engine_get_viewport_exposure(const henka_engine* engine)
{
    return engine == NULL || engine->renderer == NULL ?
        0.0f : henka_renderer_get_viewport_exposure(engine->renderer);
}
henka_result henka_engine_set_wireframe(
    henka_engine* engine,
    bool enabled)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return henka_renderer_set_wireframe(
        engine->renderer,
        enabled);
}

bool henka_engine_is_wireframe_enabled(
    const henka_engine* engine)
{
    return henka_engine_get_viewport_shading_mode(engine) ==
        HENKA_VIEWPORT_SHADING_WIREFRAME;
}
henka_result henka_engine_set_mouse_capture(henka_engine* engine, bool enabled)
{
    henka_result result;

    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_platform_set_mouse_capture(engine->platform, enabled);
    if (result == HENKA_SUCCESS)
    {
        engine->renderer->mouse_captured = enabled;
    }

    return result;
}

bool henka_engine_is_mouse_captured(const henka_engine* engine)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return false;
    }

    return engine->renderer->mouse_captured;
}

henka_result henka_engine_set_cursor(henka_engine* engine, henka_cursor_shape shape)
{
    if (engine == NULL || shape < HENKA_CURSOR_DEFAULT || shape > HENKA_CURSOR_RESIZE_VERTICAL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_platform_set_cursor(engine->platform, shape);
}

double henka_engine_get_delta_time(const henka_engine* engine)
{
    if (engine == NULL)
    {
        return 0.0;
    }

    return engine->time.delta_seconds;
}

double henka_engine_get_total_time(const henka_engine* engine)
{
    if (engine == NULL)
    {
        return 0.0;
    }

    return engine->time.total_seconds;
}

uint64_t henka_engine_get_frame_index(const henka_engine* engine)
{
    if (engine == NULL)
    {
        return 0U;
    }

    return engine->time.frame_index;
}

henka_result henka_engine_get_framebuffer_size(
    const henka_engine* engine,
    int* out_width,
    int* out_height)
{
    if (out_width != NULL)
    {
        *out_width = 0;
    }
    if (out_height != NULL)
    {
        *out_height = 0;
    }

    if (engine == NULL ||
        out_width == NULL ||
        out_height == NULL ||
        engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_width = engine->renderer->framebuffer_width;
    *out_height = engine->renderer->framebuffer_height;
    return HENKA_SUCCESS;
}

henka_result henka_engine_get_window_size(
    const henka_engine* engine,
    int* out_width,
    int* out_height)
{
    if (out_width != NULL)
    {
        *out_width = 0;
    }
    if (out_height != NULL)
    {
        *out_height = 0;
    }

    if (engine == NULL ||
        engine->platform == NULL ||
        out_width == NULL ||
        out_height == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!henka_platform_get_window_size(
            engine->platform,
            out_width,
            out_height))
    {
        return HENKA_ERROR_PLATFORM;
    }

    return HENKA_SUCCESS;
}

henka_result henka_engine_get_window_content_size(
    const henka_engine* engine,
    int* out_width,
    int* out_height)
{
    if (out_width != NULL)
    {
        *out_width = 0;
    }
    if (out_height != NULL)
    {
        *out_height = 0;
    }
    if (engine == NULL || engine->platform == NULL ||
        out_width == NULL || out_height == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_platform_get_window_content_size(
        engine->platform, out_width, out_height)
        ? HENKA_SUCCESS
        : HENKA_ERROR_PLATFORM;
}

henka_result henka_engine_get_window_display_scale(
    const henka_engine* engine,
    uint32_t* out_numerator,
    uint32_t* out_denominator)
{
    if (out_numerator != NULL)
    {
        *out_numerator = 0U;
    }
    if (out_denominator != NULL)
    {
        *out_denominator = 0U;
    }
    if (engine == NULL || engine->platform == NULL ||
        out_numerator == NULL || out_denominator == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_platform_get_window_display_scale(
        engine->platform, out_numerator, out_denominator)
        ? HENKA_SUCCESS
        : HENKA_ERROR_PLATFORM;
}

henka_result henka_engine_get_window_position(
    const henka_engine* engine,
    int* out_x,
    int* out_y)
{
    if (out_x != NULL)
    {
        *out_x = 0;
    }
    if (out_y != NULL)
    {
        *out_y = 0;
    }
    if (engine == NULL || engine->platform == NULL || out_x == NULL || out_y == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_platform_get_window_position(engine->platform, out_x, out_y)
        ? HENKA_SUCCESS
        : HENKA_ERROR_PLATFORM;
}

henka_result henka_engine_set_scene_viewport(henka_engine* engine, henka_viewport viewport)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    henka_renderer_set_scene_viewport(engine->renderer, viewport);
    if (engine->active_scene != NULL && engine->active_scene->has_camera)
    {
        henka_camera_set_aspect_ratio(&engine->active_scene->camera, henka_viewport_get_aspect_ratio(henka_renderer_get_scene_viewport(engine->renderer)));
    }

    return HENKA_SUCCESS;
}

henka_result henka_engine_get_scene_viewport(const henka_engine* engine, henka_viewport* out_viewport)
{
    if (engine == NULL || engine->renderer == NULL || out_viewport == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_viewport = henka_renderer_get_scene_viewport(engine->renderer);
    return HENKA_SUCCESS;
}

const char* henka_engine_get_asset_base_path(const henka_engine* engine)
{
    if (engine == NULL || engine->asset_base_path == NULL)
    {
        return "";
    }

    return engine->asset_base_path;
}

henka_package_mode henka_engine_get_package_mode(const henka_engine* engine)
{
    if (engine == NULL)
    {
        return HENKA_PACKAGE_MODE_DEVELOPMENT;
    }

    return engine->package_mode;
}

const char* henka_engine_get_package_mode_label(henka_package_mode package_mode)
{
    switch (package_mode)
    {
        case HENKA_PACKAGE_MODE_PACKAGED:
            return "Packaged";
        case HENKA_PACKAGE_MODE_DEVELOPMENT:
            return "Development";
        case HENKA_PACKAGE_MODE_AUTO:
        default:
            return "Auto";
    }
}

henka_result henka_engine_get_graphics_limits(const henka_engine* engine, henka_graphics_limits* out_limits)
{
    if (engine == NULL || out_limits == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (engine->renderer == NULL || engine->renderer->backend_state == NULL ||
        !engine->renderer->graphics_limits_known) return HENKA_ERROR_INVALID_STATE;
    *out_limits = engine->renderer->graphics_limits;
    return HENKA_SUCCESS;
}

henka_result henka_engine_get_diagnostics(
    const henka_engine* engine,
    henka_engine_diagnostics* out_diagnostics)
{
    henka_platform_diagnostics platform_diagnostics;
    henka_texture_residency_diagnostics texture_residency;

    if (out_diagnostics != NULL)
    {
        memset(out_diagnostics, 0, sizeof(*out_diagnostics));
    }

    if (engine == NULL || out_diagnostics == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(&texture_residency, 0, sizeof(texture_residency));
    if (engine->asset_manager != NULL)
    {
        (void)henka_assets_get_texture_residency_diagnostics(
            engine->asset_manager,
            &texture_residency);
    }

    out_diagnostics->delta_seconds = engine->time.delta_seconds;
    out_diagnostics->frame_time_milliseconds =
        engine->time.delta_seconds * 1000.0;
    out_diagnostics->frames_per_second =
        engine->time.delta_seconds > 0.0 ?
        (1.0 / engine->time.delta_seconds) : 0.0;
    out_diagnostics->frame_index = engine->time.frame_index;
    out_diagnostics->framebuffer_width =
        engine->renderer != NULL ?
        engine->renderer->framebuffer_width : 0;
    out_diagnostics->framebuffer_height =
        engine->renderer != NULL ?
        engine->renderer->framebuffer_height : 0;
    out_diagnostics->viewport_shading_mode =
        henka_engine_get_viewport_shading_mode(engine);
    out_diagnostics->viewport_exposure =
        henka_engine_get_viewport_exposure(engine);
    out_diagnostics->rendered_hdr_ready =
        henka_renderer_is_hdr_ready(engine->renderer);
    out_diagnostics->rendered_shadow_ready =
        henka_renderer_is_shadow_ready(engine->renderer);
    henka_opengl_renderer_get_bloom_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_bloom_width,
        &out_diagnostics->rendered_bloom_height,
        &out_diagnostics->rendered_bloom_ready,
        out_diagnostics->rendered_bloom_failure,
        sizeof(out_diagnostics->rendered_bloom_failure));
    henka_opengl_renderer_get_ibl_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_ibl_ready,
        out_diagnostics->rendered_ibl_failure,
        sizeof(out_diagnostics->rendered_ibl_failure));
    henka_opengl_renderer_get_temporal_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_temporal_history_ready,
        &out_diagnostics->rendered_temporal_history_valid,
        &out_diagnostics->rendered_temporal_fallback_active,
        &out_diagnostics->rendered_temporal_invalidation_count,
        out_diagnostics->rendered_temporal_invalidation_reason,
        sizeof(out_diagnostics->rendered_temporal_invalidation_reason),
        &out_diagnostics->rendered_temporal_resolve_count,
        &out_diagnostics->rendered_temporal_fallback_frame_count,
        &out_diagnostics->rendered_temporal_history_allocation_failure_count,
        &out_diagnostics->rendered_temporal_previous_history_retained,
        &out_diagnostics->rendered_motion_vectors_ready,
        &out_diagnostics->rendered_temporal_jitter_enabled,
        &out_diagnostics->rendered_temporal_jitter_x,
        &out_diagnostics->rendered_temporal_jitter_y);
    henka_opengl_renderer_get_reflection_probe_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_reflection_probe_enabled_count,
        &out_diagnostics->rendered_reflection_probe_captured_count,
        &out_diagnostics->rendered_reflection_probe_capture_active,
        &out_diagnostics->rendered_reflection_probe_capture_index,
        &out_diagnostics->rendered_reflection_probe_capture_generation,
        &out_diagnostics->rendered_reflection_probe_capture_failure_count);
    henka_opengl_renderer_get_reflection_policy_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_screen_space_reflections_active,
        &out_diagnostics->rendered_reflection_fallback_active);
    out_diagnostics->rendered_screen_space_indirect_active =
        henka_opengl_renderer_get_screen_space_indirect_active(engine->renderer);
    out_diagnostics->rendered_reflection_probe_diffuse_active =
        henka_opengl_renderer_get_reflection_probe_diffuse_active(engine->renderer);
    out_diagnostics->rendered_reflection_probe_prefilter_active =
        henka_opengl_renderer_get_reflection_probe_prefilter_active(engine->renderer);
    out_diagnostics->rendered_reflection_probe_blend_active =
        henka_opengl_renderer_get_reflection_probe_blend_active(engine->renderer);
    out_diagnostics->scene_viewport =
        henka_renderer_get_scene_viewport(engine->renderer);
    henka_opengl_renderer_get_hdr_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_hdr_requested_width,
        &out_diagnostics->rendered_hdr_requested_height,
        &out_diagnostics->rendered_hdr_allocated_width,
        &out_diagnostics->rendered_hdr_allocated_height,
        &out_diagnostics->rendered_hdr_generation,
        &out_diagnostics->rendered_hdr_framebuffer_complete,
        out_diagnostics->rendered_hdr_failure,
        sizeof(out_diagnostics->rendered_hdr_failure));
    henka_opengl_renderer_get_shadow_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_shadow_resolution,
        &out_diagnostics->rendered_shadow_generation,
        &out_diagnostics->rendered_shadow_framebuffer_complete,
        out_diagnostics->rendered_shadow_failure,
        sizeof(out_diagnostics->rendered_shadow_failure));
    henka_opengl_renderer_get_cascade_shadow_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_cascade_shadow_resolution,
        &out_diagnostics->rendered_cascade_shadow_generation,
        &out_diagnostics->rendered_cascade_shadow_framebuffer_complete,
        out_diagnostics->rendered_cascade_shadow_failure,
        sizeof(out_diagnostics->rendered_cascade_shadow_failure));
    henka_opengl_renderer_get_point_shadow_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_point_shadow_resolution,
        &out_diagnostics->rendered_point_shadow_generation,
        &out_diagnostics->rendered_point_shadow_framebuffer_complete,
        out_diagnostics->rendered_point_shadow_failure,
        sizeof(out_diagnostics->rendered_point_shadow_failure));
    henka_opengl_renderer_get_scene_diagnostics(
        engine->renderer,
        &out_diagnostics->rendered_scene_draw_calls,
        &out_diagnostics->rendered_scene_terrain_draw_calls,
        &out_diagnostics->rendered_scene_terrain_shadow_draw_calls,
        &out_diagnostics->rendered_scene_visible_entities,
        &out_diagnostics->rendered_scene_culled_entities,
        &out_diagnostics->rendered_scene_budget_dropped_entities,
        &out_diagnostics->rendered_scene_lod_entities,
        &out_diagnostics->rendered_scene_lod_fallback_entities,
        &out_diagnostics->rendered_scene_instanced_draw_calls,
        &out_diagnostics->rendered_scene_instanced_entities,
        &out_diagnostics->rendered_scene_occlusion_tested_entities,
        &out_diagnostics->rendered_scene_occlusion_culled_entities,
        &out_diagnostics->rendered_scene_transparent_sort_overflow_entities,
        &out_diagnostics->rendered_scene_cpu_time_milliseconds,
        &out_diagnostics->rendered_scene_gpu_time_milliseconds,
        &out_diagnostics->rendered_scene_gpu_timing_available,
        &out_diagnostics->rendered_scene_terrain_pass_flags);
    henka_opengl_renderer_get_memory_diagnostics(
        engine->renderer,
        &out_diagnostics->renderer_tracked_gpu_bytes,
        &out_diagnostics->renderer_tracked_gpu_peak_bytes,
        &out_diagnostics->renderer_tracked_mesh_bytes,
        &out_diagnostics->renderer_tracked_texture_bytes,
        &out_diagnostics->renderer_tracked_render_target_bytes,
        &out_diagnostics->renderer_tracked_mesh_count,
        &out_diagnostics->renderer_tracked_texture_count,
        &out_diagnostics->renderer_memory_overflow);
    out_diagnostics->texture_residency_budget_bytes = texture_residency.budget_bytes;
    out_diagnostics->texture_residency_resident_bytes = texture_residency.resident_bytes;
    out_diagnostics->texture_residency_uploaded_bytes = texture_residency.uploaded_bytes;
    out_diagnostics->texture_residency_evicted_bytes = texture_residency.evicted_bytes;
    out_diagnostics->texture_residency_trimmed_bytes = texture_residency.trimmed_bytes;
    out_diagnostics->texture_residency_demoted_bytes = texture_residency.demoted_bytes;
    out_diagnostics->texture_residency_failed_bytes = texture_residency.failed_bytes;
    out_diagnostics->texture_residency_source_failed_bytes =
        texture_residency.source_failed_bytes;
    out_diagnostics->texture_residency_unknown_failed_request_count =
        texture_residency.unknown_failed_request_count;
    out_diagnostics->texture_residency_unknown_source_failure_count =
        texture_residency.unknown_source_failure_count;
    out_diagnostics->texture_residency_managed_count =
        texture_residency.managed_texture_count > UINT32_MAX ?
        UINT32_MAX : (uint32_t)texture_residency.managed_texture_count;
    out_diagnostics->texture_residency_fallback_count =
        texture_residency.fallback_texture_count > UINT32_MAX ?
        UINT32_MAX : (uint32_t)texture_residency.fallback_texture_count;
    out_diagnostics->texture_residency_queued_request_count =
        texture_residency.queued_request_count > UINT32_MAX ?
        UINT32_MAX : (uint32_t)texture_residency.queued_request_count;
    out_diagnostics->texture_residency_completed_request_count = texture_residency.completed_request_count;
    out_diagnostics->texture_residency_failed_request_count = texture_residency.failed_request_count;
    out_diagnostics->texture_residency_cancelled_request_count = texture_residency.cancelled_request_count;
    out_diagnostics->texture_residency_eviction_count = texture_residency.eviction_count;
    out_diagnostics->texture_residency_eviction_failure_count = texture_residency.eviction_failure_count;
    out_diagnostics->texture_residency_trim_count = texture_residency.trim_count;
    out_diagnostics->texture_residency_trim_failure_count = texture_residency.trim_failure_count;
    out_diagnostics->texture_residency_pinned_count =
        texture_residency.pinned_texture_count > UINT32_MAX ?
        UINT32_MAX : (uint32_t)texture_residency.pinned_texture_count;
    out_diagnostics->texture_residency_pinned_bytes = texture_residency.pinned_bytes;
    out_diagnostics->texture_residency_progression_mode =
        texture_residency.progression_mode;
    out_diagnostics->texture_residency_budget_exceeded = texture_residency.budget_exceeded;
    out_diagnostics->wireframe_enabled =
        out_diagnostics->viewport_shading_mode ==
        HENKA_VIEWPORT_SHADING_WIREFRAME;
    out_diagnostics->mouse_captured =
        henka_engine_is_mouse_captured(engine);
    out_diagnostics->ui_visible =
        engine->active_ui != NULL &&
        henka_ui_is_visible(engine->active_ui);
    out_diagnostics->package_mode = engine->package_mode;

    memset(
        &platform_diagnostics,
        0,
        sizeof(platform_diagnostics));
    henka_platform_get_diagnostics(
        engine->platform,
        &platform_diagnostics);
    out_diagnostics->multi_window_available =
        platform_diagnostics.multi_window_available;
    out_diagnostics->main_window_focused =
        platform_diagnostics.main_window_focused;
    out_diagnostics->open_tool_window_count =
        platform_diagnostics.open_tool_window_count;
    out_diagnostics->last_window_event_route =
        platform_diagnostics.last_event_route;
    out_diagnostics->last_tool_window_id =
        platform_diagnostics.last_tool_window_id;
    out_diagnostics->last_tool_window_close_requested =
        platform_diagnostics.last_tool_window_close_requested;
    out_diagnostics->last_tool_window_resized =
        platform_diagnostics.last_tool_window_resized;
    return HENKA_SUCCESS;
}

henka_result henka_engine_request_frame_capture(
    henka_engine* engine,
    const char* path)
{
    if (engine == NULL || engine->renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_renderer_request_frame_capture(engine->renderer, path);
}

henka_result henka_engine_request_frame_capture_new(
    henka_engine* engine,
    const char* path,
    uint64_t* out_ticket)
{
    if (out_ticket) *out_ticket = 0U;
    if (!engine || !engine->renderer) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_renderer_request_frame_capture_new(engine->renderer, path, out_ticket);
}

henka_result henka_engine_get_frame_capture_receipt(
    const henka_engine* engine,
    uint64_t ticket,
    henka_frame_capture_receipt* out_receipt)
{
    if (!out_receipt) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_receipt = (henka_frame_capture_receipt){0};
    if (!engine || !engine->renderer || !ticket ||
        engine->renderer->frame_capture_receipt.ticket != ticket)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_receipt = engine->renderer->frame_capture_receipt;
    return HENKA_SUCCESS;
}

const char* henka_engine_get_user_data_base_path(const henka_engine* engine)
{
    if (engine == NULL || engine->user_data_base_path == NULL)
    {
        return "";
    }

    return engine->user_data_base_path;
}

henka_asset_manager* henka_engine_get_asset_manager(henka_engine* engine)
{
    if (engine == NULL)
    {
        return NULL;
    }

    return engine->asset_manager;
}

const henka_asset_manager* henka_engine_get_asset_manager_const(const henka_engine* engine)
{
    if (engine == NULL)
    {
        return NULL;
    }

    return engine->asset_manager;
}

bool henka_input_is_key_down(const henka_engine* engine, henka_key key)
{
    if (engine == NULL || key <= HENKA_KEY_UNKNOWN || key >= HENKA_KEY_COUNT)
    {
        return false;
    }

    return engine->input.keys_down[key];
}

bool henka_input_is_shift_down(const henka_engine* engine)
{
    return henka_input_is_key_down(engine, HENKA_KEY_LEFT_SHIFT) ||
        henka_input_is_key_down(engine, HENKA_KEY_RIGHT_SHIFT);
}

bool henka_input_is_ctrl_down(const henka_engine* engine)
{
    return henka_input_is_key_down(engine, HENKA_KEY_LEFT_CTRL) ||
        henka_input_is_key_down(engine, HENKA_KEY_RIGHT_CTRL);
}

bool henka_input_was_key_pressed(const henka_engine* engine, henka_key key)
{
    if (engine == NULL || key <= HENKA_KEY_UNKNOWN || key >= HENKA_KEY_COUNT)
    {
        return false;
    }

    return engine->input.keys_pressed[key];
}

bool henka_input_was_key_released(const henka_engine* engine, henka_key key)
{
    if (engine == NULL || key <= HENKA_KEY_UNKNOWN || key >= HENKA_KEY_COUNT)
    {
        return false;
    }

    return engine->input.keys_released[key];
}

bool henka_input_is_mouse_button_down(const henka_engine* engine, henka_mouse_button button)
{
    if (engine == NULL || button <= HENKA_MOUSE_BUTTON_UNKNOWN || button >= HENKA_MOUSE_BUTTON_COUNT)
    {
        return false;
    }

    return engine->input.mouse_buttons_down[button];
}

bool henka_input_was_mouse_button_pressed(const henka_engine* engine, henka_mouse_button button)
{
    if (engine == NULL || button <= HENKA_MOUSE_BUTTON_UNKNOWN || button >= HENKA_MOUSE_BUTTON_COUNT)
    {
        return false;
    }

    return engine->input.mouse_buttons_pressed[button];
}

bool henka_input_was_mouse_button_released(const henka_engine* engine, henka_mouse_button button)
{
    if (engine == NULL || button <= HENKA_MOUSE_BUTTON_UNKNOWN || button >= HENKA_MOUSE_BUTTON_COUNT)
    {
        return false;
    }

    return engine->input.mouse_buttons_released[button];
}

henka_vec2 henka_input_get_mouse_position(const henka_engine* engine)
{
    if (engine == NULL)
    {
        return (henka_vec2){0.0f, 0.0f};
    }

    return engine->input.mouse_position;
}

henka_vec2 henka_input_get_mouse_delta(const henka_engine* engine)
{
    if (engine == NULL)
    {
        return (henka_vec2){0.0f, 0.0f};
    }

    return engine->input.mouse_delta;
}

henka_vec2 henka_input_get_mouse_wheel_delta(const henka_engine* engine)
{
    if (engine == NULL)
    {
        return (henka_vec2){0.0f, 0.0f};
    }

    return engine->input.mouse_wheel_delta;
}

henka_input_pinch henka_input_get_pinch(const henka_engine* engine)
{
    return engine == NULL ? (henka_input_pinch){0} : engine->input.pinch;
}

henka_gamepad_snapshot henka_input_get_gamepad(const henka_engine* engine)
{
    return engine == NULL ? (henka_gamepad_snapshot){0} : engine->input.gamepad;
}

void henka_input_suspend_gamepad(henka_engine* engine)
{
    if(engine==NULL)return;
    henka_platform_suspend_gamepad(engine->platform);
    henka_gamepad_snapshot* pad=&engine->input.gamepad;
    pad->admitted=false;
    pad->raw_move=pad->raw_look=pad->move=pad->look=(henka_vec2){0.0f,0.0f};
    pad->left_trigger=pad->right_trigger=0.0f;
    pad->buttons_down=pad->buttons_pressed=pad->buttons_released=0U;
}

henka_result henka_input_list_gamepads(const henka_engine* engine,
    uint32_t* ids,size_t capacity,size_t* out_count)
{
    if (engine == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_platform_list_gamepads(engine->platform,ids,capacity,out_count);
}

henka_result henka_input_select_gamepad(henka_engine* engine,uint32_t device_id)
{
    if (engine == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_platform_select_gamepad(engine->platform,device_id);
    if (result == HENKA_SUCCESS) engine->input.gamepad=(henka_gamepad_snapshot){0};
    return result;
}

henka_result henka_input_list_controllers(const henka_engine* engine,uint32_t* ids,size_t capacity,size_t* out_count)
{
    return engine==NULL?HENKA_ERROR_INVALID_ARGUMENT:
        henka_platform_list_controllers(engine->platform,ids,capacity,out_count);
}
henka_result henka_input_read_raw_controller(const henka_engine* engine,
    uint32_t id,henka_raw_controller_info* info,int16_t* axes,size_t axis_capacity,
    uint8_t* buttons,size_t button_capacity,uint8_t* hats,size_t hat_capacity)
{
    return engine==NULL?HENKA_ERROR_INVALID_ARGUMENT:
        henka_platform_read_raw_controller(engine->platform,engine->input.automation_input_owned,
            id,info,axes,axis_capacity,buttons,button_capacity,hats,hat_capacity);
}
henka_result henka_input_select_raw_controller(henka_engine* engine,
    uint32_t id,const henka_raw_controller_layout* layout)
{
    if(engine==NULL)return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_platform_select_raw_controller(engine->platform,id,layout);
    if(result==HENKA_SUCCESS)engine->input.gamepad=(henka_gamepad_snapshot){0};
    return result;
}

const char* henka_input_get_text_input(const henka_engine* engine)
{
    return engine == NULL ? NULL : engine->input.text_input;
}

size_t henka_input_get_text_input_size(const henka_engine* engine)
{
    return engine == NULL ? 0U : engine->input.text_input_size;
}

void henka_input_clear_text_input(henka_engine* engine)
{
    if (engine != NULL)
    {
        engine->input.text_input_size = 0U;
        engine->input.text_input[0] = '\0';
        engine->input.text_input_overflowed = false;
    }
}

const char* henka_input_action_get_name(henka_input_action action)
{
    return henka_input_action_default_name(action);
}

const char* henka_input_key_get_name(henka_key key)
{
    static const char* names[HENKA_KEY_COUNT] = {
        "Unknown", "Escape", "F", "W", "A", "S", "D", "Q", "E", "G", "R", "M", "X", "Y", "Z",
        "Enter", "Left Ctrl", "Left Alt", "Left Shift", "Home", "Up", "Down", "Left", "Right",
        "Tab", "F1", "F2", "F3", "F4", "F5", "H", "Backspace", "Right Shift", "Right Ctrl", "Right Alt"};
    return key >= HENKA_KEY_UNKNOWN && key < HENKA_KEY_COUNT ? names[key] : "Unknown";
}

henka_key henka_input_key_find_by_name(const char* name)
{
    henka_key key;
    for (key = HENKA_KEY_ESCAPE; key < HENKA_KEY_COUNT; ++key)
    {
        if (henka_action_name_equals(henka_input_key_get_name(key), name))
        {
            return key;
        }
    }
    return HENKA_KEY_UNKNOWN;
}

const char* henka_input_mouse_button_get_name(henka_mouse_button button)
{
    static const char* names[HENKA_MOUSE_BUTTON_COUNT] = {"Unknown", "Mouse Left", "Mouse Right", "Mouse Middle"};
    return button >= HENKA_MOUSE_BUTTON_UNKNOWN && button < HENKA_MOUSE_BUTTON_COUNT ? names[button] : "Unknown";
}

henka_mouse_button henka_input_mouse_button_find_by_name(const char* name)
{
    henka_mouse_button button;
    for (button = HENKA_MOUSE_BUTTON_LEFT; button < HENKA_MOUSE_BUTTON_COUNT; ++button)
    {
        if (henka_action_name_equals(henka_input_mouse_button_get_name(button), name))
        {
            return button;
        }
    }
    return HENKA_MOUSE_BUTTON_UNKNOWN;
}

henka_input_action henka_input_action_find_by_name(const char* name)
{
    henka_input_action action;

    if (name == NULL || name[0] == '\0')
    {
        return HENKA_INPUT_ACTION_UNKNOWN;
    }

    for (action = HENKA_INPUT_ACTION_MOVE_FORWARD; action < HENKA_INPUT_ACTION_COUNT; ++action)
    {
        if (henka_action_name_equals(henka_input_action_default_name(action), name))
        {
            return action;
        }
    }

    return HENKA_INPUT_ACTION_UNKNOWN;
}

henka_result henka_input_bind_action_key(struct henka_engine* engine, henka_input_action action, henka_key key)
{
    if (engine == NULL || action <= HENKA_INPUT_ACTION_UNKNOWN || action >= HENKA_INPUT_ACTION_COUNT ||
        key <= HENKA_KEY_UNKNOWN || key >= HENKA_KEY_COUNT)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(engine->action_key_bindings[action], 0, sizeof(engine->action_key_bindings[action]));
    memset(engine->action_mouse_bindings[action], 0, sizeof(engine->action_mouse_bindings[action]));
    engine->action_key_bindings[action][0] = key;
    return HENKA_SUCCESS;
}

henka_result henka_input_clear_action_bindings(struct henka_engine* engine, henka_input_action action)
{
    if (engine == NULL || action <= HENKA_INPUT_ACTION_UNKNOWN || action >= HENKA_INPUT_ACTION_COUNT)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    memset(engine->action_key_bindings[action], 0, sizeof(engine->action_key_bindings[action]));
    memset(engine->action_mouse_bindings[action], 0, sizeof(engine->action_mouse_bindings[action]));
    return HENKA_SUCCESS;
}

henka_result henka_input_bind_action_mouse_button(struct henka_engine* engine, henka_input_action action, henka_mouse_button button)
{
    if (engine == NULL || action <= HENKA_INPUT_ACTION_UNKNOWN || action >= HENKA_INPUT_ACTION_COUNT ||
        button <= HENKA_MOUSE_BUTTON_UNKNOWN || button >= HENKA_MOUSE_BUTTON_COUNT)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(engine->action_key_bindings[action], 0, sizeof(engine->action_key_bindings[action]));
    memset(engine->action_mouse_bindings[action], 0, sizeof(engine->action_mouse_bindings[action]));
    engine->action_mouse_bindings[action][0] = button;
    return HENKA_SUCCESS;
}

henka_result henka_input_add_action_key_binding(struct henka_engine* engine, henka_input_action action, henka_key key)
{
    size_t index;
    if (engine == NULL || action <= HENKA_INPUT_ACTION_UNKNOWN || action >= HENKA_INPUT_ACTION_COUNT ||
        key <= HENKA_KEY_UNKNOWN || key >= HENKA_KEY_COUNT)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < HENKA_MAX_ACTION_KEY_BINDINGS; ++index)
    {
        if (engine->action_key_bindings[action][index] == key)
        {
            return HENKA_SUCCESS;
        }
        if (engine->action_key_bindings[action][index] == HENKA_KEY_UNKNOWN)
        {
            engine->action_key_bindings[action][index] = key;
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_input_add_action_mouse_button_binding(struct henka_engine* engine, henka_input_action action, henka_mouse_button button)
{
    size_t index;
    if (engine == NULL || action <= HENKA_INPUT_ACTION_UNKNOWN || action >= HENKA_INPUT_ACTION_COUNT ||
        button <= HENKA_MOUSE_BUTTON_UNKNOWN || button >= HENKA_MOUSE_BUTTON_COUNT)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < HENKA_MAX_ACTION_MOUSE_BINDINGS; ++index)
    {
        if (engine->action_mouse_bindings[action][index] == button)
        {
            return HENKA_SUCCESS;
        }
        if (engine->action_mouse_bindings[action][index] == HENKA_MOUSE_BUTTON_UNKNOWN)
        {
            engine->action_mouse_bindings[action][index] = button;
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

size_t henka_input_get_action_key_binding_count(const struct henka_engine* engine, henka_input_action action)
{
    size_t index;
    if (engine == NULL || action <= HENKA_INPUT_ACTION_UNKNOWN || action >= HENKA_INPUT_ACTION_COUNT)
    {
        return 0U;
    }
    for (index = 0U; index < HENKA_MAX_ACTION_KEY_BINDINGS && engine->action_key_bindings[action][index] != HENKA_KEY_UNKNOWN; ++index) {}
    return index;
}

henka_key henka_input_get_action_key_binding(const struct henka_engine* engine, henka_input_action action, size_t index)
{
    return engine != NULL && action > HENKA_INPUT_ACTION_UNKNOWN && action < HENKA_INPUT_ACTION_COUNT &&
        index < HENKA_MAX_ACTION_KEY_BINDINGS ? engine->action_key_bindings[action][index] : HENKA_KEY_UNKNOWN;
}

size_t henka_input_get_action_mouse_button_binding_count(const struct henka_engine* engine, henka_input_action action)
{
    size_t index;
    if (engine == NULL || action <= HENKA_INPUT_ACTION_UNKNOWN || action >= HENKA_INPUT_ACTION_COUNT)
    {
        return 0U;
    }
    for (index = 0U; index < HENKA_MAX_ACTION_MOUSE_BINDINGS && engine->action_mouse_bindings[action][index] != HENKA_MOUSE_BUTTON_UNKNOWN; ++index) {}
    return index;
}

henka_mouse_button henka_input_get_action_mouse_button_binding(const struct henka_engine* engine, henka_input_action action, size_t index)
{
    return engine != NULL && action > HENKA_INPUT_ACTION_UNKNOWN && action < HENKA_INPUT_ACTION_COUNT &&
        index < HENKA_MAX_ACTION_MOUSE_BINDINGS ? engine->action_mouse_bindings[action][index] : HENKA_MOUSE_BUTTON_UNKNOWN;
}

void henka_input_consume_key_press(struct henka_engine* engine, henka_key key)
{
    if (engine != NULL && key > HENKA_KEY_UNKNOWN && key < HENKA_KEY_COUNT)
    {
        engine->input.keys_pressed[key] = false;
    }
}

static bool henka_input_action_query_key(
    const henka_engine* engine,
    henka_input_action action,
    bool (*query_key)(const henka_engine*, henka_key),
    bool (*query_mouse)(const henka_engine*, henka_mouse_button))
{
    size_t index;

    if (engine == NULL || action <= HENKA_INPUT_ACTION_UNKNOWN || action >= HENKA_INPUT_ACTION_COUNT)
    {
        return false;
    }

    for (index = 0U; index < HENKA_MAX_ACTION_KEY_BINDINGS; ++index)
    {
        const henka_key key = engine->action_key_bindings[action][index];
        if (key > HENKA_KEY_UNKNOWN && query_key(engine, key))
        {
            return true;
        }
    }
    for (index = 0U; index < HENKA_MAX_ACTION_MOUSE_BINDINGS; ++index)
    {
        const henka_mouse_button button = engine->action_mouse_bindings[action][index];
        if (button > HENKA_MOUSE_BUTTON_UNKNOWN && query_mouse(engine, button))
        {
            return true;
        }
    }
    return false;
}

bool henka_input_action_is_down(const struct henka_engine* engine, henka_input_action action)
{
    return henka_input_action_query_key(engine, action, henka_input_is_key_down, henka_input_is_mouse_button_down);
}

bool henka_input_action_was_pressed(const struct henka_engine* engine, henka_input_action action)
{
    return henka_input_action_query_key(engine, action, henka_input_was_key_pressed, henka_input_was_mouse_button_pressed);
}

bool henka_input_action_was_released(const struct henka_engine* engine, henka_input_action action)
{
    return henka_input_action_query_key(engine, action, henka_input_was_key_released, henka_input_was_mouse_button_released);
}

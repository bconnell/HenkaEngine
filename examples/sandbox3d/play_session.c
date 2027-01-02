#include "play_session.h"
#include "door_motion.h"

#include <stdio.h>
#include <math.h>
#include <string.h>

#include <henka/character_controller.h>
#include <henka/input.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/scene_behavior_runtime.h>

#include "../../engine/src/core/checked.h"
#include "../../engine/src/core/sha256_internal.h"
#define SANDBOX3D_PLAY_SESSION_MAX_PROJECT_ROOT_BYTES HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES
#define SANDBOX3D_PLAY_SESSION_FIXED_DELTA_SECONDS (1.0f / SANDBOX3D_PLAY_TICKS_PER_SECOND)

typedef struct sandbox3d_play_snapshot
{
    henka_scene_document_id document_id;
    henka_entity entity;
    henka_transform transform;
    bool visible;
    bool renderer_enabled;
    henka_physics_body_id body;
    henka_character_controller* character_controller;
    float character_controller_max_speed;
    sandbox3d_door_motion door;
    henka_vec3 last_ground_sample;
    double grounded_distance;
    double travel_heading;
} sandbox3d_play_snapshot;

typedef struct sandbox3d_play_billiards
{
    henka_physics_body_id balls[SANDBOX3D_BILLIARDS_BALLS],pockets[SANDBOX3D_BILLIARDS_POCKETS];
    henka_transform cue_home;
    henka_vec3 initial_aim,table_center,table_half_extents;
    float surface_y,radius;
    uint32_t pocketed_mask,shots,scratches;
    bool prepared,active,scratch,restored;
} sandbox3d_play_billiards;

typedef struct sandbox3d_play_air_hockey
{
    sandbox3d_air_hockey_rules rules;
    henka_entity movers[3];
    henka_transform initial[3];
    henka_vec3 center,half;
    henka_vec2 direction;
    bool active,dirty;
} sandbox3d_play_air_hockey;

typedef struct sandbox3d_play_foosball
{
    sandbox3d_foos_rules rules;
    henka_vec2 input;
    unsigned row;
    bool active,dirty;
} sandbox3d_play_foosball;

struct sandbox3d_play_session
{
    sandbox3d_scene_document_bridge* bridge;
    henka_physics_world* physics_world;
    sandbox3d_play_physics_mode physics_mode;
    sandbox3d_billiards_binding billiards_binding;
    sandbox3d_play_billiards billiards;
    sandbox3d_air_hockey_binding air_hockey_binding;
    sandbox3d_play_air_hockey air_hockey;
    sandbox3d_foosball_binding foosball_binding;
    sandbox3d_play_foosball foosball;
    bool physics_mode_applied,previous_ccd,previous_angular;
    size_t collider_override_count,joint_count;
    sandbox3d_play_collider_override collider_overrides[SANDBOX3D_PLAY_MAX_COLLIDER_OVERRIDES];
    sandbox3d_play_joint_config joints[HENKA_PHYSICS_MAX_JOINTS];
    henka_script_host* script_host;
    henka_script_state_store* script_state_store;
    henka_script_state_store* project_state_store;
    const henka_script_project_state_grant* project_grants;
    size_t project_grant_count;
    const sandbox3d_door_state_binding* door_states;
    size_t door_state_count;
    henka_scene_behavior_runtime* behavior_runtime;
    sandbox3d_play_input_query input_query;
    henka_vec2 movement_stick;
    bool gamepad_jump;
    void* input_user_data;
    henka_vec3 observer_position;
    bool observer_position_valid;
    henka_scene_document_id player_controller_id;
    float player_eye_height;
    sandbox3d_play_session_state state;
    henka_result last_error;
    henka_scene_document_id last_collider_failure_document_id;
    uint64_t frame_index;
    uint64_t activation;
    henka_weather_track* weather_track;
    henka_script_weather_checkpoint weather_checkpoint;
    henka_weather_player weather_player;
    henka_scene_weather_state weather_before;
    uint32_t weather_remainder;
    char project_root[SANDBOX3D_PLAY_SESSION_MAX_PROJECT_ROOT_BYTES];
    size_t snapshot_count,snapshot_capacity;
    sandbox3d_play_snapshot* snapshots;
    size_t character_controller_count,character_controller_capacity;
    sandbox3d_play_character_controller_config* character_controllers;
    henka_audio_system* audio_system;
    henka_asset_manager* audio_asset_manager;
    henka_audio_emitter** audio_emitters;
};

static size_t sandbox3d_play_session_find_snapshot(
    const sandbox3d_play_session* session,
    henka_scene_document_id document_id)
{
    size_t index;
    if (session == NULL || document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        return SIZE_MAX;
    }
    for (index = 0U; index < session->snapshot_count; ++index)
    {
        if (session->snapshots[index].document_id == document_id)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

#include "billiards_runtime.inc"
static henka_result sandbox3d_foosball_save(sandbox3d_play_session* s);
#include "air_hockey_runtime.inc"
#include "foosball_runtime.inc"

static const sandbox3d_door_state_binding* sandbox3d_play_door_state(
    const sandbox3d_play_session* session,henka_scene_document_id id)
{
    for(size_t i=0;i<session->door_state_count;++i)
        if(session->door_states[i].door_id==id)return &session->door_states[i];
    return NULL;
}

static henka_result sandbox3d_play_door_state_read(const sandbox3d_play_session* session,
    const sandbox3d_door_state_binding* binding,bool* open,bool* present)
{
    henka_script_state_value value;
    henka_result r=henka_script_state_store_get(session->project_state_store,binding->project,binding->key,&value,present);
    if(r!=HENKA_SUCCESS)return r;
    if(*present&&value.type!=HENKA_SCRIPT_STATE_VALUE_BOOL)return HENKA_ERROR_INVALID_STATE;
    *open=*present&&value.as.boolean;
    return HENKA_SUCCESS;
}

static size_t sandbox3d_play_session_find_snapshot_by_body(
    const sandbox3d_play_session* session,
    henka_physics_body_id body)
{
    size_t index;
    if (session == NULL || body == HENKA_INVALID_PHYSICS_BODY_ID)
    {
        return SIZE_MAX;
    }
    for (index = 0U; index < session->snapshot_count; ++index)
    {
        if (session->snapshots[index].body == body)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static size_t sandbox3d_play_session_find_character_controller(
    const sandbox3d_play_session* session,
    henka_scene_document_id document_id)
{
    size_t index;
    if (session == NULL || document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        return SIZE_MAX;
    }
    for (index = 0U; index < session->character_controller_count; ++index)
    {
        if (session->character_controllers[index].document_id == document_id)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static bool sandbox3d_play_session_character_controller_config_valid(
    const sandbox3d_play_session* session,
    const sandbox3d_play_character_controller_config* config)
{
    henka_entity entity;
    henka_scene_document_object object;
    return session != NULL && config != NULL &&
        config->document_id != HENKA_INVALID_SCENE_DOCUMENT_ID &&
        isfinite(config->radius) && config->radius > 0.0f &&
        isfinite(config->half_height) && config->half_height >= 0.0f &&
        isfinite(config->max_speed) && config->max_speed > 0.0f &&
        isfinite(config->jump_speed) && config->jump_speed >= 0.0f &&
        isfinite(config->acceleration) && config->acceleration >= 0.0f &&
        isfinite(config->deceleration) && config->deceleration >= 0.0f &&
        isfinite(config->air_control) && config->air_control >= 0.0f &&
        config->air_control <= 1.0f &&
        isfinite(config->slope_limit_degrees) &&
        config->slope_limit_degrees >= 0.0f &&
        config->slope_limit_degrees <= 90.0f &&
        isfinite(config->step_height) && config->step_height>=0 &&
        isfinite(config->ground_snap) && config->ground_snap>=0 &&
        config->layer != 0U && config->mask != 0U &&
        sandbox3d_scene_document_bridge_get_entity(
            session->bridge, config->document_id, &entity) == HENKA_SUCCESS &&
        sandbox3d_scene_document_bridge_get_runtime_object(
            session->bridge, config->document_id, &object) == HENKA_SUCCESS &&
        !object.physics.enabled &&
        config->step_height<=2*((double)config->radius*fmax(fabs(object.transform.scale.x),fabs(object.transform.scale.z))+
            (double)config->half_height*fabs(object.transform.scale.y)) &&
        config->ground_snap<=2*((double)config->radius*fmax(fabs(object.transform.scale.x),fabs(object.transform.scale.z))+
            (double)config->half_height*fabs(object.transform.scale.y));
}

static sandbox3d_play_character_controller_config
sandbox3d_play_session_character_controller_config_from_object(
    henka_scene_document_id document_id,
    const henka_scene_document_object* object)
{
    const henka_scene_document_character_controller* authored;
    if (object == NULL)
    {
        return (sandbox3d_play_character_controller_config){0};
    }
    authored = &object->character_controller;
    return (sandbox3d_play_character_controller_config){
        document_id,
        authored->radius,
        authored->half_height,
        authored->max_speed,
        authored->jump_speed,
        authored->acceleration,
        authored->deceleration,
        authored->air_control,
        authored->slope_limit_degrees,
        authored->layer,
        authored->mask,0,0,false};
}

static henka_result sandbox3d_play_session_make_character_controller(
    sandbox3d_play_session* session,
    const sandbox3d_play_character_controller_config* config,
    henka_scene* scene,
    henka_entity entity,
    henka_transform transform,
    henka_character_controller** out_controller,
    henka_physics_body_id* out_body)
{
    henka_character_controller_desc desc;
    henka_character_controller_state state = {0};
    henka_character_controller* controller = NULL;
    henka_result result;

    if (out_controller == NULL || out_body == NULL || session == NULL ||
        config == NULL || scene == NULL || entity == HENKA_INVALID_ENTITY ||
        !sandbox3d_play_session_character_controller_config_valid(
            session, config))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_controller = NULL;
    *out_body = HENKA_INVALID_PHYSICS_BODY_ID;
    desc = (henka_character_controller_desc){
        transform,
        config->radius,
        config->max_speed,
        config->jump_speed,
        config->layer,
        config->mask,
        scene,
        entity,
        config->half_height};
    result = henka_character_controller_create(
        session->physics_world, &desc, &controller);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    *out_controller = controller;
    result = henka_character_controller_set_movement_tuning(
        controller, config->acceleration, config->deceleration);
    if (result == HENKA_SUCCESS)
    {
        result = henka_character_controller_set_air_control(
            controller, config->air_control);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_character_controller_set_slope_limit(
            controller, config->slope_limit_degrees);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_character_controller_set_traversal(controller,config->step_height,
            config->ground_snap,config->tangent_slopes);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_character_controller_get_state(controller, &state);
    }
    if (result != HENKA_SUCCESS)
    {
        const henka_result destroy_result =
            henka_character_controller_destroy(controller);
        if (destroy_result == HENKA_SUCCESS)
        {
            *out_controller = NULL;
        }
        return destroy_result != HENKA_SUCCESS ? destroy_result : result;
    }
    *out_body = state.body;
    return HENKA_SUCCESS;
}

static henka_script_lifecycle_event sandbox3d_play_session_event_to_lifecycle(
    henka_physics_event_type event_type)
{
    switch (event_type)
    {
        case HENKA_PHYSICS_EVENT_COLLISION_ENTER:
            return HENKA_SCRIPT_LIFECYCLE_COLLISION_ENTER;
        case HENKA_PHYSICS_EVENT_COLLISION_STAY:
            return HENKA_SCRIPT_LIFECYCLE_COLLISION_STAY;
        case HENKA_PHYSICS_EVENT_COLLISION_EXIT:
            return HENKA_SCRIPT_LIFECYCLE_COLLISION_EXIT;
        case HENKA_PHYSICS_EVENT_TRIGGER_ENTER:
            return HENKA_SCRIPT_LIFECYCLE_TRIGGER_ENTER;
        case HENKA_PHYSICS_EVENT_TRIGGER_STAY:
            return HENKA_SCRIPT_LIFECYCLE_TRIGGER_STAY;
        case HENKA_PHYSICS_EVENT_TRIGGER_EXIT:
            return HENKA_SCRIPT_LIFECYCLE_TRIGGER_EXIT;
        default:
            return HENKA_SCRIPT_LIFECYCLE_EVENT;
    }
}

static henka_result sandbox3d_play_session_dispatch_physics_events(
    sandbox3d_play_session* session)
{
    const henka_physics_event* events;
    size_t event_count = 0U;
    size_t event_index;
    if (session == NULL || session->behavior_runtime == NULL ||
        session->physics_world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    events = henka_physics_world_get_events(session->physics_world, &event_count);
    if (events == NULL && event_count != 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (event_index = 0U; event_index < event_count; ++event_index)
    {
        const henka_physics_event* event = &events[event_index];
        const henka_script_lifecycle_event lifecycle =
            sandbox3d_play_session_event_to_lifecycle(event->type);
        const size_t first_index = sandbox3d_play_session_find_snapshot_by_body(
            session, event->contact.body_a);
        const size_t second_index = sandbox3d_play_session_find_snapshot_by_body(
            session, event->contact.body_b);
        henka_script_behavior_batch_report report;
        henka_result result;
        if (lifecycle == HENKA_SCRIPT_LIFECYCLE_EVENT ||
            first_index == SIZE_MAX || second_index == SIZE_MAX)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result = henka_scene_behavior_runtime_dispatch_signal_for_entity(
            session->behavior_runtime,
            session->snapshots[first_index].document_id,
            lifecycle,
            SANDBOX3D_PLAY_SESSION_FIXED_DELTA_SECONDS,
            session->frame_index,
            0U,
            session->snapshots[second_index].document_id,
            session->snapshots[second_index].document_id,
            (uint32_t)event->type,
            &report);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        if (second_index != first_index)
        {
            result = henka_scene_behavior_runtime_dispatch_signal_for_entity(
                session->behavior_runtime,
                session->snapshots[second_index].document_id,
                lifecycle,
                SANDBOX3D_PLAY_SESSION_FIXED_DELTA_SECONDS,
                session->frame_index,
                0U,
                session->snapshots[first_index].document_id,
                session->snapshots[first_index].document_id,
                (uint32_t)event->type,
                &report);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
        }
    }
    return HENKA_SUCCESS;
}

static void sandbox3d_play_session_set_result_value(
    henka_script_api_value* out_value,
    henka_result result)
{
    if (out_value != NULL)
    {
        out_value->type = HENKA_SCRIPT_API_VALUE_RESULT;
        out_value->as.result = result;
    }
}

static henka_result sandbox3d_play_session_script_dispatch(
    void* user_data,
    uint32_t api_id,
    const henka_script_api_value* arguments,
    size_t argument_count,
    henka_script_api_value* out_value)
{
    sandbox3d_play_session* session =
        (sandbox3d_play_session*)user_data;
    size_t snapshot_index;
    henka_entity entity;
    henka_transform transform;
    henka_result result;
    if (session == NULL || arguments == NULL || out_value == NULL ||
        session->bridge == NULL || session->physics_world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (argument_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    switch (api_id)
    {
        case HENKA_SCRIPT_API_ENTITY_IS_VALID:
            if (argument_count != 1U ||
                arguments[0].type != HENKA_SCRIPT_API_VALUE_ENTITY)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            snapshot_index = sandbox3d_play_session_find_snapshot(
                session, arguments[0].as.entity);
            out_value->type = HENKA_SCRIPT_API_VALUE_BOOL;
            out_value->as.boolean = snapshot_index != SIZE_MAX &&
                henka_scene_is_entity_valid(
                    sandbox3d_scene_document_bridge_get_scene(session->bridge),
                    session->snapshots[snapshot_index].entity);
            return HENKA_SUCCESS;

        case HENKA_SCRIPT_API_TRANSFORM_GET_POSITION:
            if (argument_count != 1U ||
                arguments[0].type != HENKA_SCRIPT_API_VALUE_ENTITY)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            snapshot_index = sandbox3d_play_session_find_snapshot(
                session, arguments[0].as.entity);
            if (snapshot_index == SIZE_MAX ||
                henka_scene_get_entity_transform(
                    sandbox3d_scene_document_bridge_get_scene(session->bridge),
                    session->snapshots[snapshot_index].entity,
                    &transform) != HENKA_SUCCESS)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            out_value->type = HENKA_SCRIPT_API_VALUE_VEC3;
            out_value->as.vec3 = transform.position;
            return HENKA_SUCCESS;

        case HENKA_SCRIPT_API_TRANSFORM_SET_POSITION:
            if (argument_count != 2U ||
                arguments[0].type != HENKA_SCRIPT_API_VALUE_ENTITY ||
                arguments[1].type != HENKA_SCRIPT_API_VALUE_VEC3 ||
                !isfinite(arguments[1].as.vec3.x) ||
                !isfinite(arguments[1].as.vec3.y) ||
                !isfinite(arguments[1].as.vec3.z))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            snapshot_index = sandbox3d_play_session_find_snapshot(
                session, arguments[0].as.entity);
            if (snapshot_index == SIZE_MAX ||
                henka_scene_get_entity_transform(
                    sandbox3d_scene_document_bridge_get_scene(session->bridge),
                    session->snapshots[snapshot_index].entity,
                    &transform) != HENKA_SUCCESS)
            {
                sandbox3d_play_session_set_result_value(
                    out_value, HENKA_ERROR_INVALID_ARGUMENT);
                return HENKA_SUCCESS;
            }
            if(session->snapshots[snapshot_index].door.enabled)
            {
                sandbox3d_play_session_set_result_value(out_value,HENKA_ERROR_INVALID_STATE);
                return HENKA_SUCCESS;
            }
            entity = session->snapshots[snapshot_index].entity;
            {
                const henka_transform previous_transform = transform;
                transform.position = arguments[1].as.vec3;
                result = henka_scene_set_entity_transform(
                    sandbox3d_scene_document_bridge_get_scene(session->bridge),
                    entity,
                    transform);
                if (result == HENKA_SUCCESS &&
                    session->snapshots[snapshot_index].body != HENKA_INVALID_PHYSICS_BODY_ID)
                {
                    result = henka_physics_body_set_transform(
                        session->physics_world,
                        session->snapshots[snapshot_index].body,
                        transform,
                        false);
                    if (result != HENKA_SUCCESS)
                    {
                        (void)henka_scene_set_entity_transform(
                            sandbox3d_scene_document_bridge_get_scene(session->bridge),
                            entity,
                            previous_transform);
                    }
                }
            }
            sandbox3d_play_session_set_result_value(out_value, result);
            return HENKA_SUCCESS;

        case HENKA_SCRIPT_API_PHYSICS_APPLY_IMPULSE:
            if (argument_count != 2U ||
                arguments[0].type != HENKA_SCRIPT_API_VALUE_ENTITY ||
                arguments[1].type != HENKA_SCRIPT_API_VALUE_VEC3 ||
                !isfinite(arguments[1].as.vec3.x) ||
                !isfinite(arguments[1].as.vec3.y) ||
                !isfinite(arguments[1].as.vec3.z))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            snapshot_index = sandbox3d_play_session_find_snapshot(
                session, arguments[0].as.entity);
            result = snapshot_index == SIZE_MAX ||
                session->snapshots[snapshot_index].body == HENKA_INVALID_PHYSICS_BODY_ID
                ? HENKA_ERROR_INVALID_ARGUMENT
                : henka_physics_body_apply_impulse(
                    session->physics_world,
                    session->snapshots[snapshot_index].body,
                    arguments[1].as.vec3);
            sandbox3d_play_session_set_result_value(out_value, result);
            return HENKA_SUCCESS;

        case HENKA_SCRIPT_API_EVENTS_EMIT:
            if (argument_count != 2U ||
                arguments[0].type != HENKA_SCRIPT_API_VALUE_EVENT_ID ||
                arguments[1].type != HENKA_SCRIPT_API_VALUE_ENTITY ||
                arguments[0].as.event_id == 0U ||
                arguments[1].as.entity == HENKA_INVALID_ENTITY)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            result = henka_script_host_emit_event(
                session->script_host,
                arguments[0].as.event_id,
                arguments[1].as.entity,
                session->frame_index);
            sandbox3d_play_session_set_result_value(out_value, result);
            return result;

        case HENKA_SCRIPT_API_INPUT_IS_ACTION_DOWN:
            if (argument_count != 1U ||
                arguments[0].type != HENKA_SCRIPT_API_VALUE_ACTION_ID)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            out_value->type = HENKA_SCRIPT_API_VALUE_BOOL;
            out_value->as.boolean = session->input_query != NULL &&
                arguments[0].as.action_id != 0U &&
                session->input_query(
                    session->input_user_data,
                    arguments[0].as.action_id);
            return HENKA_SUCCESS;

        case HENKA_SCRIPT_API_INTERACTION_TRY:
            if (argument_count != 1U ||
                arguments[0].type != HENKA_SCRIPT_API_VALUE_ENTITY)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            snapshot_index = sandbox3d_play_session_find_snapshot(
                session, arguments[0].as.entity);
            if (snapshot_index == SIZE_MAX || !session->observer_position_valid)
            {
                sandbox3d_play_session_set_result_value(
                    out_value,
                    (henka_result)HENKA_INTERACTION_RESULT_UNAVAILABLE);
                return HENKA_SUCCESS;
            }
            out_value->type = HENKA_SCRIPT_API_VALUE_RESULT;
            out_value->as.result = (henka_result)henka_scene_can_interact(
                sandbox3d_scene_document_bridge_get_scene(session->bridge),
                session->snapshots[snapshot_index].entity,
                session->observer_position);
            return HENKA_SUCCESS;

        case HENKA_SCRIPT_API_AUDIO_STOP:
        case HENKA_SCRIPT_API_AUDIO_RESTART:
        case HENKA_SCRIPT_API_AUDIO_IS_PLAYING:
        case HENKA_SCRIPT_API_AUDIO_PLAY:
        case HENKA_SCRIPT_API_AUDIO_PAUSE:
        case HENKA_SCRIPT_API_AUDIO_RESUME:
        case HENKA_SCRIPT_API_AUDIO_SET_GAIN:
        case HENKA_SCRIPT_API_AUDIO_SET_PITCH:
        case HENKA_SCRIPT_API_AUDIO_SET_LOOPING:
        case HENKA_SCRIPT_API_AUDIO_SET_SPATIAL:
        case HENKA_SCRIPT_API_AUDIO_SET_BUS:
        case HENKA_SCRIPT_API_AUDIO_SEEK:
            if (((api_id == HENKA_SCRIPT_API_AUDIO_STOP ||
                  api_id == HENKA_SCRIPT_API_AUDIO_RESTART ||
                  api_id == HENKA_SCRIPT_API_AUDIO_IS_PLAYING ||
                  api_id == HENKA_SCRIPT_API_AUDIO_PLAY ||
                  api_id == HENKA_SCRIPT_API_AUDIO_PAUSE ||
                  api_id == HENKA_SCRIPT_API_AUDIO_RESUME) &&
                 argument_count != 1U) ||
                ((api_id == HENKA_SCRIPT_API_AUDIO_SET_GAIN ||
                  api_id == HENKA_SCRIPT_API_AUDIO_SET_PITCH ||
                  api_id == HENKA_SCRIPT_API_AUDIO_SET_LOOPING ||
                  api_id == HENKA_SCRIPT_API_AUDIO_SET_SPATIAL ||
                  api_id == HENKA_SCRIPT_API_AUDIO_SET_BUS ||
                  api_id == HENKA_SCRIPT_API_AUDIO_SEEK) &&
                 argument_count != 2U) ||
                arguments[0].type != HENKA_SCRIPT_API_VALUE_ENTITY ||
                ((api_id == HENKA_SCRIPT_API_AUDIO_SET_GAIN ||
                  api_id == HENKA_SCRIPT_API_AUDIO_SET_PITCH) &&
                 (argument_count != 2U ||
                  arguments[1].type != HENKA_SCRIPT_API_VALUE_FLOAT32)) ||
                ((api_id == HENKA_SCRIPT_API_AUDIO_SET_LOOPING ||
                  api_id == HENKA_SCRIPT_API_AUDIO_SET_SPATIAL) &&
                 (argument_count != 2U ||
                  arguments[1].type != HENKA_SCRIPT_API_VALUE_BOOL)) ||
                ((api_id == HENKA_SCRIPT_API_AUDIO_SET_BUS ||
                  api_id == HENKA_SCRIPT_API_AUDIO_SEEK) &&
                 (argument_count != 2U ||
                  arguments[1].type != HENKA_SCRIPT_API_VALUE_I32)))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            snapshot_index = sandbox3d_play_session_find_snapshot(
                session, arguments[0].as.entity);
            if (snapshot_index == SIZE_MAX ||
                session->audio_emitters[snapshot_index] == NULL)
            {
                if (api_id == HENKA_SCRIPT_API_AUDIO_IS_PLAYING)
                {
                    out_value->type = HENKA_SCRIPT_API_VALUE_BOOL;
                    out_value->as.boolean = false;
                    return HENKA_SUCCESS;
                }
                sandbox3d_play_session_set_result_value(
                    out_value, HENKA_ERROR_INVALID_ARGUMENT);
                return HENKA_SUCCESS;
            }
            if (api_id == HENKA_SCRIPT_API_AUDIO_IS_PLAYING)
            {
                out_value->type = HENKA_SCRIPT_API_VALUE_BOOL;
                out_value->as.boolean = henka_audio_emitter_is_playing(
                    session->audio_emitters[snapshot_index]);
                return HENKA_SUCCESS;
            }
            switch (api_id)
            {
                case HENKA_SCRIPT_API_AUDIO_STOP:
                    result = henka_audio_emitter_stop(
                        session->audio_emitters[snapshot_index]);
                    break;
                case HENKA_SCRIPT_API_AUDIO_RESTART:
                    result = henka_audio_emitter_restart(
                        session->audio_emitters[snapshot_index]);
                    break;
                case HENKA_SCRIPT_API_AUDIO_PLAY:
                    result = henka_audio_emitter_play(
                        session->audio_emitters[snapshot_index]);
                    break;
                case HENKA_SCRIPT_API_AUDIO_PAUSE:
                    result = henka_audio_emitter_pause(
                        session->audio_emitters[snapshot_index]);
                    break;
                case HENKA_SCRIPT_API_AUDIO_RESUME:
                    result = henka_audio_emitter_resume(
                        session->audio_emitters[snapshot_index]);
                    break;
                case HENKA_SCRIPT_API_AUDIO_SET_GAIN:
                    result = henka_audio_emitter_set_gain(
                        session->audio_emitters[snapshot_index], arguments[1].as.f32);
                    break;
                case HENKA_SCRIPT_API_AUDIO_SET_PITCH:
                    result = henka_audio_emitter_set_pitch(
                        session->audio_emitters[snapshot_index], arguments[1].as.f32);
                    break;
                case HENKA_SCRIPT_API_AUDIO_SET_LOOPING:
                    result = henka_audio_emitter_set_looping(
                        session->audio_emitters[snapshot_index], arguments[1].as.boolean);
                    break;
                case HENKA_SCRIPT_API_AUDIO_SET_SPATIAL:
                    result = henka_audio_emitter_set_spatial(
                        session->audio_emitters[snapshot_index], arguments[1].as.boolean);
                    break;
                case HENKA_SCRIPT_API_AUDIO_SET_BUS:
                    result = (arguments[1].as.i32 < 0 ||
                        arguments[1].as.i32 >= (int32_t)HENKA_AUDIO_BUS_COUNT)
                        ? HENKA_ERROR_INVALID_ARGUMENT
                        : henka_audio_emitter_set_bus(
                            session->audio_emitters[snapshot_index],
                            (henka_audio_bus)arguments[1].as.i32);
                    break;
                case HENKA_SCRIPT_API_AUDIO_SEEK:
                    result = arguments[1].as.i32 < 0
                        ? HENKA_ERROR_INVALID_ARGUMENT
                        : henka_audio_emitter_seek(
                            session->audio_emitters[snapshot_index],
                            (size_t)arguments[1].as.i32);
                    break;
                default:
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    break;
            }
            sandbox3d_play_session_set_result_value(out_value, result);
            return HENKA_SUCCESS;

        default:
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
}

static henka_result sandbox3d_play_session_bind_script_host(
    sandbox3d_play_session* session)
{
    const henka_script_api_function* functions = NULL;
    size_t function_count = 0U;
    size_t index;
    henka_result result;
    if (session == NULL ||
        henka_script_api_schema_get(&functions, &function_count) != HENKA_SUCCESS ||
        functions == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_script_host_create(&session->script_host);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    for (index = 0U; index < function_count; ++index)
    {
        result = henka_script_host_bind_api(
            session->script_host,
            functions[index].id,
            &(size_t){0U});
        if (result != HENKA_SUCCESS)
        {
            henka_script_host_destroy(session->script_host);
            session->script_host = NULL;
            return result;
        }
    }
    result = henka_script_host_set_state_store(
        session->script_host,
        session->script_state_store);
    if (result != HENKA_SUCCESS)
    {
        henka_script_host_destroy(session->script_host);
        session->script_host = NULL;
        return result;
    }
    if (session->project_state_store)
        result=henka_script_host_set_project_state(session->script_host,session->project_state_store,
            session->project_grants,session->project_grant_count);
    if (result!=HENKA_SUCCESS)
    {
        henka_script_host_destroy(session->script_host);session->script_host=NULL;
        return result;
    }
    return henka_script_host_set_dispatcher(
        session->script_host,
        sandbox3d_play_session_script_dispatch,
        session);
}

static void sandbox3d_play_session_clear_snapshot(
    sandbox3d_play_snapshot* snapshot)
{
    if (snapshot != NULL)
    {
        *snapshot = (sandbox3d_play_snapshot){
            HENKA_INVALID_SCENE_DOCUMENT_ID,
            HENKA_INVALID_ENTITY,
            henka_transform_identity(),
            false,
            true,
            HENKA_INVALID_PHYSICS_BODY_ID,
            NULL,
            0.0f,{0},{0.0f,0.0f,0.0f},0.0,0.0};
    }
}

static henka_result sandbox3d_play_session_destroy_bodies(
    sandbox3d_play_session* session)
{
    size_t index;
    henka_result result = HENKA_SUCCESS;
    for (index = 0U; index < session->snapshot_count; ++index)
    {
        sandbox3d_play_snapshot* snapshot = &session->snapshots[index];
        if (snapshot->character_controller != NULL)
        {
            const henka_result destroy_result =
                henka_character_controller_destroy(
                    snapshot->character_controller);
            if (destroy_result != HENKA_SUCCESS && result == HENKA_SUCCESS)
            {
                result = destroy_result;
            }
            if (destroy_result == HENKA_SUCCESS)
            {
                snapshot->character_controller = NULL;
                snapshot->body = HENKA_INVALID_PHYSICS_BODY_ID;
            }
            else
            {
                continue;
            }
        }
        if (snapshot->body != HENKA_INVALID_PHYSICS_BODY_ID)
        {
            const henka_result destroy_result = henka_physics_body_destroy(
                session->physics_world,
                snapshot->body);
            if (destroy_result != HENKA_SUCCESS && result == HENKA_SUCCESS)
            {
                result = destroy_result;
            }
            if (destroy_result == HENKA_SUCCESS)
            {
                snapshot->body = HENKA_INVALID_PHYSICS_BODY_ID;
            }
        }
    }
    return result;
}

static void sandbox3d_play_session_destroy_audio_emitters(
    sandbox3d_play_session* session)
{
    size_t index;
    if (session == NULL)
    {
        return;
    }
    for (index = 0U; index < session->snapshot_count; ++index)
    {
        henka_audio_emitter_destroy(session->audio_emitters[index]);
        session->audio_emitters[index] = NULL;
    }
}

static henka_result sandbox3d_play_session_set_audio_paused(
    sandbox3d_play_session* session,
    bool paused)
{
    size_t index;
    if (session == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < session->snapshot_count; ++index)
    {
        henka_audio_emitter* emitter = session->audio_emitters[index];
        henka_audio_voice_info voice_info;
        henka_result result;
        if (emitter == NULL || !henka_audio_emitter_is_valid(emitter))
        {
            continue;
        }
        if (henka_audio_emitter_get_voice_info(emitter, &voice_info) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result = paused
            ? henka_audio_voice_pause(session->audio_system, voice_info.id)
            : henka_audio_voice_resume(session->audio_system, voice_info.id);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_play_session_restore_scene(sandbox3d_play_session* session);

static henka_result sandbox3d_play_session_restore_physics_mode(sandbox3d_play_session* s)
{
    if (!s->physics_mode_applied) return HENKA_SUCCESS;
    henka_result r=henka_physics_world_set_continuous_collision(s->physics_world,s->previous_ccd);
    if (r==HENKA_SUCCESS) r=henka_physics_world_set_angular_collision(s->physics_world,s->previous_angular);
    if (r==HENKA_SUCCESS) s->physics_mode_applied=false;
    return r;
}

static henka_result sandbox3d_play_session_apply_physics_mode(sandbox3d_play_session* s)
{
    if (s->physics_mode==SANDBOX3D_PLAY_PHYSICS_INHERIT) return HENKA_SUCCESS;
    s->previous_ccd=henka_physics_world_get_continuous_collision(s->physics_world);
    s->previous_angular=henka_physics_world_get_angular_collision(s->physics_world);
    henka_result r=henka_physics_world_set_continuous_collision(s->physics_world,true);
    if (r!=HENKA_SUCCESS) return r;
    s->physics_mode_applied=true;
    return henka_physics_world_set_angular_collision(s->physics_world,
        s->physics_mode==SANDBOX3D_PLAY_PHYSICS_ANGULAR);
}

/* Bound weather is an owned Play-session snapshot, never an editable
 * HWTK draft. A paused procedural sky avoids a competing cloud clock. */
static bool sandbox3d_play_weather_clock_admitted(henka_scene* scene)
{
    henka_scene_environment_desc environment;
    return henka_scene_get_environment(scene,&environment)==HENKA_SUCCESS&&
        environment.mode==HENKA_SCENE_ENVIRONMENT_PROCEDURAL&&!environment.time_of_day_enabled;
}
/* Canonical track identity is computed from resident validated HWTK bytes,
 * not a second filesystem read or a platform struct representation. */
static henka_result sandbox3d_weather_checkpoint_identity(
    const henka_scene_document_weather_binding* binding,const henka_weather_track* track,
    henka_script_weather_checkpoint* out)
{
    unsigned char* bytes=henka_malloc(HENKA_WEATHER_TRACK_MAX_BYTES);
    if(!bytes)return HENKA_ERROR_OUT_OF_MEMORY;
    size_t length=0;
    henka_result r=henka_weather_track_encode(track,bytes,HENKA_WEATHER_TRACK_MAX_BYTES,&length);
    henka_sha256_state digest;
    if(r==HENKA_SUCCESS&&(!henka_sha256_init(&digest)||!henka_sha256_update(&digest,bytes,length)||
        !henka_sha256_final(&digest,out->sha256)))r=HENKA_ERROR_INVALID_STATE;
    henka_free(bytes);
    if(r==HENKA_SUCCESS)
    {
        memcpy(out->relative_path,binding->relative_path,sizeof(out->relative_path));
        out->initial_tick=binding->initial_tick;
        out->tick=binding->initial_tick;
        out->ticks_per_second=track->ticks_per_second;
        out->sub_tick_denominator=SANDBOX3D_PLAY_TICKS_PER_SECOND;
    }
    return r;
}
static henka_result sandbox3d_weather_checkpoint_match(
    const henka_weather_track* track,const henka_script_weather_checkpoint* wanted,
    henka_script_weather_checkpoint* actual)
{
    if(!wanted->relative_path[0])return HENKA_SUCCESS;
    if(strcmp(wanted->relative_path,actual->relative_path)||strcmp(wanted->sha256,actual->sha256)||
        wanted->initial_tick!=actual->initial_tick||wanted->ticks_per_second!=actual->ticks_per_second||
        wanted->sub_tick_denominator!=actual->sub_tick_denominator||
        wanted->sub_tick_numerator>=wanted->sub_tick_denominator)
        return HENKA_ERROR_INVALID_STATE;
    const uint64_t last=track->keys[track->count-1U].tick;
    if((track->loop_period&&wanted->tick>=track->loop_period)||
        (!track->loop_period&&(wanted->tick>last||wanted->tick<actual->initial_tick||
            (wanted->tick==last&&wanted->sub_tick_numerator))))
        return HENKA_ERROR_INVALID_STATE;
    actual->tick=wanted->tick;
    actual->sub_tick_numerator=wanted->sub_tick_numerator;
    return HENKA_SUCCESS;
}
henka_result sandbox3d_play_validate_weather_checkpoint(const henka_scene_document* document,
    const char* root,const henka_script_state_store* store)
{
    henka_script_weather_checkpoint wanted={0},actual={0};
    henka_result r=henka_script_state_store_get_weather_checkpoint(store,&wanted);
    if(r!=HENKA_SUCCESS||!wanted.relative_path[0])return r;
    henka_scene_document_weather_binding binding;
    r=henka_scene_document_get_weather_binding(document,&binding);
    if(r!=HENKA_SUCCESS)return r;
    if(!binding.relative_path[0])return HENKA_ERROR_INVALID_STATE;
    henka_weather_track* track=henka_malloc(sizeof(*track));
    if(!track)return HENKA_ERROR_OUT_OF_MEMORY;
    r=henka_scene_document_load_bound_weather_track(document,root,track);
    if(r==HENKA_SUCCESS)r=sandbox3d_weather_checkpoint_identity(&binding,track,&actual);
    if(r==HENKA_SUCCESS)r=sandbox3d_weather_checkpoint_match(track,&wanted,&actual);
    henka_free(track);
    return r;
}
static henka_result sandbox3d_play_prepare_weather(sandbox3d_play_session* session)
{
    const henka_scene_document* document=sandbox3d_scene_document_bridge_get_document(session->bridge);
    henka_scene_document_weather_binding binding;
    henka_script_weather_checkpoint wanted={0},actual={0};
    henka_result r=henka_scene_document_get_weather_binding(document,&binding);
    if(r==HENKA_SUCCESS&&session->script_state_store)
        r=henka_script_state_store_get_weather_checkpoint(session->script_state_store,&wanted);
    if(r!=HENKA_SUCCESS)return r;
    if(!binding.relative_path[0])return wanted.relative_path[0]?HENKA_ERROR_INVALID_STATE:HENKA_SUCCESS;
    henka_scene* scene=sandbox3d_scene_document_bridge_get_scene(session->bridge);
    if(!sandbox3d_play_weather_clock_admitted(scene))return HENKA_ERROR_INVALID_STATE;
    henka_scene_weather_state before;
    r=henka_scene_get_weather(scene,&before);
    if(r!=HENKA_SUCCESS)return r;
    henka_weather_track* track=henka_malloc(sizeof(*track));
    if(!track)return HENKA_ERROR_OUT_OF_MEMORY;
    r=henka_scene_document_load_bound_weather_track(document,session->project_root,track);
    if(r==HENKA_SUCCESS)r=sandbox3d_weather_checkpoint_identity(&binding,track,&actual);
    if(r==HENKA_SUCCESS)r=sandbox3d_weather_checkpoint_match(track,&wanted,&actual);
    henka_weather_player player={0};
    if(r==HENKA_SUCCESS)r=henka_weather_player_seek(scene,track,&player,actual.tick);
    if(r!=HENKA_SUCCESS){henka_free(track);return r;}
    session->weather_track=track;
    session->weather_player=player;
    session->weather_before=before;
    session->weather_remainder=actual.sub_tick_numerator;
    session->weather_checkpoint=actual;
    return HENKA_SUCCESS;
}
static henka_result sandbox3d_play_release_weather(sandbox3d_play_session* session)
{
    if(!session->weather_track) return HENKA_SUCCESS;
    henka_result r=henka_scene_apply_weather(sandbox3d_scene_document_bridge_get_scene(session->bridge),
        &session->weather_before);
    if(r==HENKA_SUCCESS)
    {
        henka_free(session->weather_track);
        session->weather_track=NULL;
        session->weather_player.tick=0U;
        session->weather_remainder=0U;
    }
    return r;
}
static henka_result sandbox3d_play_advance_weather(sandbox3d_play_session* session)
{
    henka_scene* scene=sandbox3d_scene_document_bridge_get_scene(session->bridge);
    if(!session->weather_track)
        return henka_scene_advance_precipitation(scene,SANDBOX3D_PLAY_SESSION_FIXED_DELTA_SECONDS);
    if(!sandbox3d_play_weather_clock_admitted(scene)) return HENKA_ERROR_INVALID_STATE;
    /* Integer rate conversion: one 60 Hz simulation tick contributes
     * exactly the asset rate numerator. No float accumulation or frame cap. */
    const uint64_t total=(uint64_t)session->weather_track->ticks_per_second+session->weather_remainder;
    const uint64_t whole=total/SANDBOX3D_PLAY_TICKS_PER_SECOND;
    const uint32_t fraction=(uint32_t)(total%SANDBOX3D_PLAY_TICKS_PER_SECOND);
    henka_result r=henka_weather_player_advance(scene,session->weather_track,&session->weather_player,whole);
    if(r==HENKA_SUCCESS)
    {
        const henka_weather_track* t=session->weather_track;
        session->weather_remainder=!t->loop_period&&
            session->weather_player.tick==t->keys[t->count-1U].tick?0U:fraction;
    }
    return r;
}
henka_result sandbox3d_play_session_get_weather_view(const sandbox3d_play_session* session,
    sandbox3d_play_weather_view* out_view)
{
    if(!session||!out_view) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_view=(sandbox3d_play_weather_view){0};
    if(session->weather_track)
    {
        out_view->bound=true;
        out_view->tick=session->weather_player.tick;
        out_view->ticks_per_second=session->weather_track->ticks_per_second;
        out_view->sub_tick_numerator=session->weather_remainder;
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_play_session_abort_start(
    sandbox3d_play_session* session)
{
    if (session == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    sandbox3d_air_hockey_retire(session);
    sandbox3d_foosball_retire(session);
    sandbox3d_play_session_destroy_audio_emitters(session);
    if (session->behavior_runtime != NULL)
    {
        (void)henka_scene_behavior_runtime_dispatch(
            session->behavior_runtime,
            HENKA_SCRIPT_LIFECYCLE_DESTROY,
            0.0f,
            session->frame_index,
            &(henka_script_behavior_batch_report){0});
        (void)henka_scene_behavior_runtime_dispatch(
            session->behavior_runtime,
            HENKA_SCRIPT_LIFECYCLE_STOP,
            0.0f,
            session->frame_index,
            &(henka_script_behavior_batch_report){0});
        henka_scene_behavior_runtime_destroy(session->behavior_runtime);
        session->behavior_runtime = NULL;
    }
    henka_script_host_destroy(session->script_host);
    session->script_host = NULL;
    const henka_result weather=sandbox3d_play_release_weather(session);
    const henka_result restore=sandbox3d_play_session_restore_scene(session);
    const henka_result bodies=sandbox3d_play_session_destroy_bodies(session);
    const henka_result mode=bodies==HENKA_SUCCESS?sandbox3d_play_session_restore_physics_mode(session):HENKA_SUCCESS;
    const henka_result end=bodies==HENKA_SUCCESS && sandbox3d_scene_document_bridge_is_play_locked(session->bridge)?
        sandbox3d_scene_document_bridge_end_play(session->bridge):HENKA_SUCCESS;
    const henka_result result=weather!=HENKA_SUCCESS?weather:restore!=HENKA_SUCCESS?restore:bodies!=HENKA_SUCCESS?bodies:
        mode!=HENKA_SUCCESS?mode:end;
    if (result==HENKA_SUCCESS)
    {
        session->snapshot_count=0;
        session->state=SANDBOX3D_PLAY_SESSION_STOPPED;
    }
    else session->state=SANDBOX3D_PLAY_SESSION_FAILED;
    return result;
}

static henka_result sandbox3d_play_session_abort_start_with_error(
    sandbox3d_play_session* session,
    henka_result error)
{
    const henka_result cleanup=sandbox3d_play_session_abort_start(session);
    if (cleanup!=HENKA_SUCCESS) error=cleanup;
    if (session != NULL)
    {
        session->last_error = error;
    }
    return error;
}

static henka_result sandbox3d_play_session_restore_scene(
    sandbox3d_play_session* session)
{
    size_t index;
    for (index = 0U; index < session->snapshot_count; ++index)
    {
        const sandbox3d_play_snapshot* snapshot = &session->snapshots[index];
        if (!henka_scene_is_entity_valid(
                sandbox3d_scene_document_bridge_get_scene(session->bridge),
                snapshot->entity))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    for (index = 0U; index < session->snapshot_count; ++index)
    {
        const sandbox3d_play_snapshot* snapshot = &session->snapshots[index];
        henka_scene* scene = sandbox3d_scene_document_bridge_get_scene(session->bridge);
        if (henka_scene_set_entity_transform(scene, snapshot->entity, snapshot->transform) != HENKA_SUCCESS ||
            henka_scene_set_entity_visible(scene, snapshot->entity, snapshot->visible) != HENKA_SUCCESS ||
            henka_scene_set_entity_renderer_enabled(
                scene, snapshot->entity, snapshot->renderer_enabled) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_create_with_project_root(
    sandbox3d_scene_document_bridge* bridge,
    henka_physics_world* physics_world,
    const char* project_root,
    sandbox3d_play_session** out_session)
{
    sandbox3d_play_session* session;
    int written;
    if (out_session == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_session = NULL;
    if (bridge == NULL || physics_world == NULL || project_root == NULL ||
        project_root[0] == '\0' ||
        sandbox3d_scene_document_bridge_validate(bridge) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    session = (sandbox3d_play_session*)henka_calloc(1U, sizeof(*session));
    if (session == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    session->bridge = bridge;
    session->physics_world = physics_world;
    session->state = SANDBOX3D_PLAY_SESSION_STOPPED;
    session->last_error = HENKA_SUCCESS;
    written = snprintf(
        session->project_root,
        sizeof(session->project_root),
        "%s",
        project_root);
    if (written < 0 || (size_t)written >= sizeof(session->project_root))
    {
        henka_free(session);
        return HENKA_ERROR_LIMIT;
    }
    *out_session = session;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_create(
    sandbox3d_scene_document_bridge* bridge,
    henka_physics_world* physics_world,
    sandbox3d_play_session** out_session)
{
    return sandbox3d_play_session_create_with_project_root(
        bridge, physics_world, ".", out_session);
}

void sandbox3d_play_session_destroy(sandbox3d_play_session* session)
{
    if (session == NULL)
    {
        return;
    }
    if (session->state != SANDBOX3D_PLAY_SESSION_STOPPED)
    {
        (void)sandbox3d_play_session_stop(session);
    }
    sandbox3d_air_hockey_retire(session);
    sandbox3d_foosball_retire(session);
    henka_free(session->snapshots);
    henka_free(session->audio_emitters);
    henka_free(session->character_controllers);
    henka_free(session->weather_track);
    henka_free(session);
}

sandbox3d_play_session_state sandbox3d_play_session_get_state(
    const sandbox3d_play_session* session)
{
    return session == NULL
        ? SANDBOX3D_PLAY_SESSION_FAILED
        : session->state;
}

henka_result sandbox3d_play_session_get_last_error(
    const sandbox3d_play_session* session)
{
    return session == NULL ? HENKA_ERROR_INVALID_ARGUMENT : session->last_error;
}

henka_scene_document_id sandbox3d_play_session_get_last_collider_failure_document_id(
    const sandbox3d_play_session* session)
{
    return session == NULL ? HENKA_INVALID_SCENE_DOCUMENT_ID : session->last_collider_failure_document_id;
}

henka_script_host* sandbox3d_play_session_get_script_host(
    const sandbox3d_play_session* session)
{
    return session == NULL ? NULL : session->script_host;
}

henka_result sandbox3d_play_session_set_script_state_store(
    sandbox3d_play_session* session,
    henka_script_state_store* store)
{
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_STOPPED ||
        (store && store==session->project_state_store))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    session->script_state_store = store;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_project_state(sandbox3d_play_session* session,
    henka_script_state_store* store,const henka_script_project_state_grant* grants,size_t count)
{
    if (!session || session->state!=SANDBOX3D_PLAY_SESSION_STOPPED || !store ||
        session->door_state_count || store==session->script_state_store) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_script_project_state_validate_grants(grants,count);
    if (result!=HENKA_SUCCESS) return result;
    session->project_state_store=store;session->project_grants=grants;session->project_grant_count=count;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_door_states(sandbox3d_play_session* session,
    const sandbox3d_door_state_binding* bindings,size_t count)
{
    if(!session||session->state!=SANDBOX3D_PLAY_SESSION_STOPPED||
       (count&&(!bindings||!session->project_state_store)))return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result r=sandbox3d_door_states_validate(
        sandbox3d_scene_document_bridge_get_document(session->bridge),session->project_state_store,
        session->project_grants,session->project_grant_count,bindings,count);
    if(r!=HENKA_SUCCESS)return r;
    session->door_states=bindings;session->door_state_count=count;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_audio_system(
    sandbox3d_play_session* session,
    henka_audio_system* audio_system)
{
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_STOPPED)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    session->audio_system = audio_system;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_audio_asset_manager(
    sandbox3d_play_session* session,
    henka_asset_manager* asset_manager)
{
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_STOPPED)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    session->audio_asset_manager = asset_manager;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_input_context(
    sandbox3d_play_session* session,
    sandbox3d_play_input_query input_query,
    void* input_user_data,
    henka_vec3 observer_position)
{
    return sandbox3d_play_session_set_input_context_with_stick(session,input_query,input_user_data,
        observer_position,(henka_vec2){0.0f,0.0f},false);
}

henka_result sandbox3d_play_session_set_input_context_with_stick(
    sandbox3d_play_session* session,
    sandbox3d_play_input_query input_query,
    void* input_user_data,
    henka_vec3 observer_position, henka_vec2 movement_stick, bool gamepad_jump)
{
    if (session == NULL ||
        !isfinite(movement_stick.x) || !isfinite(movement_stick.y) ||
        hypot((double)movement_stick.x,(double)movement_stick.y)>1.000001 ||
        !isfinite(observer_position.x) ||
        !isfinite(observer_position.y) ||
        !isfinite(observer_position.z))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    session->movement_stick = movement_stick;
    session->gamepad_jump = gamepad_jump;
    session->input_query = input_query;
    session->input_user_data = input_user_data;
    session->observer_position = observer_position;
    session->observer_position_valid = true;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_player_controller(
    sandbox3d_play_session* session, henka_scene_document_id id, float eye_height)
{
    henka_scene_document_object object = {0};
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_STOPPED ||
        !isfinite(eye_height)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (id != HENKA_INVALID_SCENE_DOCUMENT_ID &&
        (sandbox3d_scene_document_bridge_get_runtime_object(session->bridge, id, &object) != HENKA_SUCCESS ||
        !object.character_controller.enabled ||
        object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID))
        return HENKA_ERROR_INVALID_ARGUMENT;
    session->player_controller_id = id;
    session->player_eye_height = eye_height;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_get_character_motion(
    const sandbox3d_play_session* session,henka_scene_document_id id,
    sandbox3d_character_motion* out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=(sandbox3d_character_motion){0};
    if (!session || id==HENKA_INVALID_SCENE_DOCUMENT_ID) return HENKA_ERROR_INVALID_ARGUMENT;
    if (session->state!=SANDBOX3D_PLAY_SESSION_RUNNING && session->state!=SANDBOX3D_PLAY_SESSION_PAUSED)
        return HENKA_ERROR_INVALID_STATE;
    const size_t index=sandbox3d_play_session_find_snapshot(session,id);
    if (index==SIZE_MAX || !session->snapshots[index].character_controller)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_character_controller_state state;
    henka_result r=henka_character_controller_get_state(session->snapshots[index].character_controller,&state);
    if (r!=HENKA_SUCCESS) return r;
    const henka_vec3 v=state.velocity;
    if (!isfinite(v.x) || !isfinite(v.y) || !isfinite(v.z)) return HENKA_ERROR_NUMERIC_RANGE;
    double forward=-v.z,right=v.x;
    if (id==session->player_controller_id)
    {
        henka_camera camera;
        r=henka_scene_get_camera(sandbox3d_scene_document_bridge_get_scene(session->bridge),&camera);
        if (r!=HENKA_SUCCESS) return r;
        if (!isfinite(camera.yaw_radians)) return HENKA_ERROR_NUMERIC_RANGE;
        const double c=cos(camera.yaw_radians),sine=sin(camera.yaw_radians);
        forward=c*v.x+sine*v.z;
        right=-sine*v.x+c*v.z;
    }
    *out=(sandbox3d_character_motion){v,state.ground_normal,forward,right,hypot(v.x,v.z),
        session->snapshots[index].grounded_distance,session->snapshots[index].travel_heading,
        session->frame_index,state.grounded};
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_bind_stride(const sandbox3d_play_session* session,
    henka_scene_document_id actor,sandbox3d_stride_clock* clock)
{
    if (!clock) return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_character_motion motion;
    const henka_result r=sandbox3d_play_session_get_character_motion(session,actor,&motion);
    if (r==HENKA_SUCCESS) *clock=(sandbox3d_stride_clock){session,session->activation,actor,motion.fixed_tick,0.0,0.0};
    return r;
}

static henka_result sandbox3d_stride_ticks(const henka_skeletal_clip* clip,
    henka_skeletal_playback mode,double cycle,double distance,uint64_t elapsed,
    double* fraction,uint64_t* ticks)
{
    if (!isfinite(cycle) || cycle<0.0 || !isfinite(*fraction) || *fraction<0.0 || *fraction>=1.0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (cycle==0.0)
    {
        *fraction=0.0;
        *ticks=elapsed;
        return HENKA_SUCCESS;
    }
    if (mode!=HENKA_SKELETAL_LOOP || !clip) return HENKA_ERROR_INVALID_ARGUMENT;
    const double total=*fraction+distance*(double)henka_skeletal_clip_get_duration(clip)/cycle;
    /* Beyond consecutive binary64 integers, a fractional tick cannot be carried. */
    if (!isfinite(total) || total<0.0 || total>=0x1p53) return HENKA_ERROR_NUMERIC_RANGE;
    *ticks=(uint64_t)total;
    *fraction=total-(double)*ticks;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_advance_stride(const sandbox3d_play_session* session,
    sandbox3d_stride_clock* clock,henka_skeletal_player* player,
    double active_distance,double incoming_distance,henka_skeleton_pose* out)
{
    if (!clock || !player || !out || (!player->incoming && incoming_distance!=0.0))
        return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_character_motion motion;
    henka_result r=sandbox3d_play_session_get_character_motion(session,clock->actor,&motion);
    if (r!=HENKA_SUCCESS) return r;
    if (clock->owner!=session || clock->activation!=session->activation ||
        !motion.fixed_tick || clock->fixed_tick!=motion.fixed_tick-1U)
        return HENKA_ERROR_INVALID_STATE;
    sandbox3d_stride_clock next=*clock;
    const uint64_t frame=clock->fixed_tick%SANDBOX3D_PLAY_TICKS_PER_SECOND;
    const uint64_t elapsed=(frame+1U)*HENKA_SKELETAL_TICKS_PER_SECOND/SANDBOX3D_PLAY_TICKS_PER_SECOND-
        frame*HENKA_SKELETAL_TICKS_PER_SECOND/SANDBOX3D_PLAY_TICKS_PER_SECOND;
    uint64_t active=0U,incoming=0U;
    r=sandbox3d_stride_ticks(player->active,player->active_mode,active_distance,
        motion.grounded_distance,elapsed,&next.active_fraction,&active);
    const bool fading=player->incoming!=NULL;
    if (r==HENKA_SUCCESS && fading)
        r=sandbox3d_stride_ticks(player->incoming,player->incoming_mode,incoming_distance,
            motion.grounded_distance,elapsed,&next.incoming_fraction,&incoming);
    if (r!=HENKA_SUCCESS) return r;
    if (!player->playing) next=*clock;
    r=henka_skeletal_player_advance_subticks(player,active,incoming,elapsed,
        next.active_fraction,next.incoming_fraction,out);
    if (r!=HENKA_SUCCESS) return r;
    if (fading && !player->incoming)
    {
        next.active_fraction=next.incoming_fraction;
        next.incoming_fraction=0.0;
    }
    next.fixed_tick=motion.fixed_tick;
    *clock=next;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_get_player_eye(
    const sandbox3d_play_session* session, henka_scene_document_id* out_id,
    henka_vec3* out_eye)
{
    if (out_id) *out_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    if (!session || !out_id || !out_eye) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_scene_document_id player_id = session->player_controller_id;
    if (player_id == HENKA_INVALID_SCENE_DOCUMENT_ID) return HENKA_SUCCESS;
    if (session->state != SANDBOX3D_PLAY_SESSION_RUNNING) return HENKA_ERROR_INVALID_STATE;
    const size_t index = sandbox3d_play_session_find_snapshot(session, player_id);
    henka_transform transform = {0};
    if (index == SIZE_MAX || !session->snapshots[index].character_controller ||
        henka_scene_get_entity_world_transform(sandbox3d_scene_document_bridge_get_scene(session->bridge),
            session->snapshots[index].entity, &transform) != HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_STATE;
    henka_vec3 eye = transform.position;
    eye.y += session->player_eye_height;
    if (!isfinite(eye.x) || !isfinite(eye.y) || !isfinite(eye.z))
        return HENKA_ERROR_NUMERIC_RANGE;
    *out_eye = eye;
    *out_id = player_id;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_validate_player_spawn(
    const sandbox3d_play_session* session,henka_scene_document_id expected)
{
    if (!session || !expected || session->player_controller_id!=expected ||
        session->state!=SANDBOX3D_PLAY_SESSION_RUNNING) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t index=sandbox3d_play_session_find_snapshot(session,expected);
    if (index==SIZE_MAX || !session->snapshots[index].character_controller)
        return HENKA_ERROR_INVALID_STATE;
    const sandbox3d_play_snapshot* snapshot=&session->snapshots[index];
    henka_transform actual;
    henka_result pose=henka_scene_get_entity_world_transform(sandbox3d_scene_document_bridge_get_scene(session->bridge),
        snapshot->entity,&actual);
    if (pose!=HENKA_SUCCESS) return pose;
    /* Route v1 explicitly names the authored root controller transform.
     * Do not silently accept a startup script substituting another spawn. */
    if (actual.position.x!=snapshot->transform.position.x ||
        actual.position.y!=snapshot->transform.position.y ||
        actual.position.z!=snapshot->transform.position.z) return HENKA_ERROR_INVALID_STATE;
    henka_physics_sweep_hit hit={0};
    const henka_result result=henka_physics_world_sweep_body(session->physics_world,
        session->snapshots[index].body,(henka_vec3){0},false,&hit);
    return result==HENKA_SUCCESS && hit.hit && hit.penetration>0.0f ? HENKA_ERROR_INVALID_STATE : result;
}

static henka_result sandbox3d_play_session_resolve_interaction(
    const sandbox3d_play_session* session, henka_ray ray,
    henka_scene_document_id actor_id, sandbox3d_play_interaction_target* out_target,
    bool availability_only)
{
    henka_entity actor = HENKA_INVALID_ENTITY;
    henka_entity hit = HENKA_INVALID_ENTITY;
    henka_vec3 observer;
    henka_scene* scene;
    if (out_target == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_target = (sandbox3d_play_interaction_target){HENKA_INTERACTION_RESULT_UNAVAILABLE,
        HENKA_INVALID_SCENE_DOCUMENT_ID,HENKA_INVALID_ENTITY};
    if (session == NULL || session->bridge == NULL ||
        session->state != SANDBOX3D_PLAY_SESSION_RUNNING) return HENKA_ERROR_INVALID_STATE;
    scene = sandbox3d_scene_document_bridge_get_scene(session->bridge);
    if (scene == NULL) return HENKA_ERROR_INVALID_STATE;
    if (actor_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        henka_transform transform;
        const size_t at = sandbox3d_play_session_find_snapshot(session, actor_id);
        if (at == SIZE_MAX || henka_scene_get_entity_world_transform(scene,
                session->snapshots[at].entity,&transform) != HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        actor = session->snapshots[at].entity;
        observer = transform.position;
    }
    else
    {
        if (!session->observer_position_valid) return HENKA_SUCCESS;
        observer = session->observer_position;
    }
    out_target->result=availability_only
        ? (henka_scene_find_available_interaction(scene,ray,actor,observer,&hit)
            ? HENKA_INTERACTION_RESULT_AVAILABLE : HENKA_INTERACTION_RESULT_UNAVAILABLE)
        : henka_scene_query_interaction(scene,ray,actor,observer,&hit);
    if (out_target->result == HENKA_INTERACTION_RESULT_AVAILABLE)
    {
        for (size_t i=0U;i<session->snapshot_count;++i)
        {
            if (session->snapshots[i].entity == hit)
            {
                henka_scene_document_id id=session->snapshots[i].document_id;
                /* Only explicitly interactive visible pieces of this exact
                 * native binding may delegate the nearest hit to their table.
                 * The table's own availability/range remains authoritative. */
                if(session->air_hockey_binding.table)
                {
                    for(size_t part=0;part<9U;++part)
                    {
                        if(id!=session->air_hockey_binding.bodies[part])continue;
                        const size_t owner=sandbox3d_play_session_find_snapshot(session,session->air_hockey_binding.table);
                        if(owner==SIZE_MAX||!henka_scene_is_entity_visible(scene,session->snapshots[owner].entity)||
                            !henka_scene_is_entity_renderer_enabled(scene,session->snapshots[owner].entity))
                        {
                            out_target->result=HENKA_INTERACTION_RESULT_UNAVAILABLE;
                            return HENKA_SUCCESS;
                        }
                        hit=session->snapshots[owner].entity;
                        out_target->result=henka_scene_can_interact(scene,hit,observer);
                        if(out_target->result!=HENKA_INTERACTION_RESULT_AVAILABLE)
                        {
                            if(availability_only)out_target->result=HENKA_INTERACTION_RESULT_UNAVAILABLE;
                            return HENKA_SUCCESS;
                        }
                        id=session->air_hockey_binding.table;
                        break;
                    }
                }
                if(sandbox3d_foosball_part(&session->foosball_binding,id))
                {
                    const size_t owner=sandbox3d_play_session_find_snapshot(session,session->foosball_binding.table);
                    if(owner==SIZE_MAX||!henka_scene_is_entity_visible(scene,session->snapshots[owner].entity)||
                        !henka_scene_is_entity_renderer_enabled(scene,session->snapshots[owner].entity))
                    {out_target->result=HENKA_INTERACTION_RESULT_UNAVAILABLE;return HENKA_SUCCESS;}
                    hit=session->snapshots[owner].entity;
                    out_target->result=henka_scene_can_interact(scene,hit,observer);
                    if(out_target->result!=HENKA_INTERACTION_RESULT_AVAILABLE)
                    {if(availability_only)out_target->result=HENKA_INTERACTION_RESULT_UNAVAILABLE;return HENKA_SUCCESS;}
                    id=session->foosball_binding.table;
                }
                out_target->document_id = id;
                out_target->runtime_entity = hit;
                return HENKA_SUCCESS;
            }
        }
        /* Runtime-only objects have no verified authored target identity. */
        out_target->result = HENKA_INTERACTION_RESULT_UNAVAILABLE;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_query_interaction(
    const sandbox3d_play_session* session,henka_ray ray,
    henka_scene_document_id actor_id,sandbox3d_play_interaction_target* out_target)
{
    return sandbox3d_play_session_resolve_interaction(session,ray,actor_id,out_target,false);
}

henka_result sandbox3d_play_session_query_available_interaction(
    const sandbox3d_play_session* session,henka_ray ray,
    henka_scene_document_id actor_id,sandbox3d_play_interaction_target* out_target)
{
    return sandbox3d_play_session_resolve_interaction(session,ray,actor_id,out_target,true);
}

henka_result sandbox3d_play_session_interact(
    sandbox3d_play_session* session, henka_ray ray,
    henka_scene_document_id actor_id, sandbox3d_play_interaction_target* out_target)
{
    henka_script_behavior_batch_report report;
    henka_result result = sandbox3d_play_session_query_interaction(session,ray,actor_id,out_target);
    if (result != HENKA_SUCCESS || out_target->result != HENKA_INTERACTION_RESULT_AVAILABLE)
        return result;
    if (session->behavior_runtime == NULL) return HENKA_ERROR_INVALID_STATE;
    const size_t at=sandbox3d_play_session_find_snapshot(session,out_target->document_id);
    if(at!=SIZE_MAX&&session->snapshots[at].door.enabled)
    {
        sandbox3d_play_snapshot* snapshot=&session->snapshots[at];
        const bool was_requested=snapshot->door.requested;
        result=sandbox3d_door_motion_request(&snapshot->door,session->physics_world,snapshot->body,actor_id);
        const sandbox3d_door_state_binding* binding=sandbox3d_play_door_state(session,snapshot->document_id);
        if(result==HENKA_SUCCESS&&binding&&!was_requested&&snapshot->door.requested)
        {
            bool open=false,present=false;
            result=sandbox3d_play_door_state_read(session,binding,&open,&present);
            if(result==HENKA_SUCCESS&&open)result=HENKA_ERROR_INVALID_STATE;
            if(result==HENKA_SUCCESS&&!present)
                result=henka_script_state_store_set(session->project_state_store,binding->project,binding->key,
                    (henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_BOOL,.as.boolean=false});
            if(result!=HENKA_SUCCESS)snapshot->door.requested=false;
        }
        if(result!=HENKA_SUCCESS)
        {
            session->state=SANDBOX3D_PLAY_SESSION_PAUSED_ERROR;
            session->last_error=result;
        }
        return result;
    }
    result = henka_scene_behavior_runtime_dispatch_signal_for_entity(
        session->behavior_runtime,out_target->document_id,HENKA_SCRIPT_LIFECYCLE_INTERACT,
        SANDBOX3D_PLAY_SESSION_FIXED_DELTA_SECONDS,session->frame_index,0U,
        actor_id,actor_id,(uint32_t)out_target->result,&report);
    if (result != HENKA_SUCCESS)
    {
        session->state = SANDBOX3D_PLAY_SESSION_PAUSED_ERROR;
        session->last_error = result;
    }
    return result;
}

henka_result sandbox3d_play_session_dispatch_dialogue(
    sandbox3d_play_session* session,henka_scene_document_id target_id,
    henka_scene_document_id actor_id,const henka_dialogue* dialogue,
    const henka_dialogue_event* event,uint64_t* delivered_revision)
{
    if (!session || session->state!=SANDBOX3D_PLAY_SESSION_RUNNING || !session->behavior_runtime ||
        !dialogue || !event || !delivered_revision) return HENKA_ERROR_INVALID_STATE;
    const size_t target=sandbox3d_play_session_find_snapshot(session,target_id);
    const size_t actor=sandbox3d_play_session_find_snapshot(session,actor_id);
    henka_scene* scene=sandbox3d_scene_document_bridge_get_scene(session->bridge);
    if (target==SIZE_MAX || !henka_scene_is_entity_valid(scene,session->snapshots[target].entity) ||
        (actor_id!=HENKA_INVALID_SCENE_DOCUMENT_ID &&
         (actor==SIZE_MAX || !henka_scene_is_entity_valid(scene,session->snapshots[actor].entity))))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const uint64_t previous=*delivered_revision;
    henka_script_behavior_batch_report report;
    const henka_result result=henka_scene_behavior_runtime_dispatch_dialogue(session->behavior_runtime,
        target_id,actor_id,dialogue,event,delivered_revision,session->frame_index,&report);
    if (result!=HENKA_SUCCESS && *delivered_revision!=previous)
    {
        /* Never retry a claimed choice after a partially executed backend
         * callback. The State batch was discarded by its transaction. */
        session->state=SANDBOX3D_PLAY_SESSION_PAUSED_ERROR;
        session->last_error=result;
    }
    return result;
}

henka_result sandbox3d_play_session_try_automatic_dialogue(
    sandbox3d_play_session* session,henka_scene_document_id target_id,
    henka_scene_document_id actor_id,henka_dialogue* dialogue,uint64_t* delivered_revision,
    const henka_automatic_dialogue_trigger* trigger,henka_dialogue_event* out_event)
{
    if(!session || session->state!=SANDBOX3D_PLAY_SESSION_RUNNING || !session->behavior_runtime ||
        !dialogue || !delivered_revision || !trigger || !out_event) return HENKA_ERROR_INVALID_STATE;
    const size_t target=sandbox3d_play_session_find_snapshot(session,target_id);
    const size_t actor=sandbox3d_play_session_find_snapshot(session,actor_id);
    henka_scene* scene=sandbox3d_scene_document_bridge_get_scene(session->bridge);
    if(target==SIZE_MAX || actor==SIZE_MAX || target==actor ||
        !henka_scene_is_entity_valid(scene,session->snapshots[target].entity) ||
        !henka_scene_is_entity_valid(scene,session->snapshots[actor].entity)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_scene_behavior_runtime_try_automatic_dialogue(session->behavior_runtime,
        target_id,actor_id,dialogue,delivered_revision,session->frame_index,trigger,out_event);
    if(result!=HENKA_SUCCESS)
    {
        session->state=SANDBOX3D_PLAY_SESSION_PAUSED_ERROR;
        session->last_error=result;
    }
    return result;
}

henka_result sandbox3d_play_session_set_character_controller(
    sandbox3d_play_session* session,
    const sandbox3d_play_character_controller_config* config)
{
    size_t index;
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_STOPPED ||
        !sandbox3d_play_session_character_controller_config_valid(
            session, config))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    index = sandbox3d_play_session_find_character_controller(
        session, config->document_id);
    if (index == SIZE_MAX)
    {
        if(session->character_controller_count==session->character_controller_capacity)
        {
            size_t n,capacity,bytes;
            if(!henka_checked_size_add(session->character_controller_count,1U,&n)||
                !henka_checked_array_capacity(session->character_controller_capacity,n,8U,
                    sizeof(*session->character_controllers),HENKA_SCENE_ENTITY_SLOT_CAPACITY,&capacity)||
                !henka_checked_size_multiply(capacity,sizeof(*session->character_controllers),&bytes))
                return HENKA_ERROR_LIMIT;
            sandbox3d_play_character_controller_config* controllers=henka_realloc(session->character_controllers,bytes);
            if(!controllers)return HENKA_ERROR_OUT_OF_MEMORY;
            session->character_controllers=controllers;session->character_controller_capacity=capacity;
        }
        index = session->character_controller_count;
        ++session->character_controller_count;
    }
    session->character_controllers[index] = *config;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_clear_character_controller(
    sandbox3d_play_session* session,
    henka_scene_document_id document_id)
{
    size_t index;
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_STOPPED ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    index = sandbox3d_play_session_find_character_controller(
        session, document_id);
    if (index == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (index + 1U < session->character_controller_count)
    {
        memmove(
            &session->character_controllers[index],
            &session->character_controllers[index + 1U],
            (session->character_controller_count - index - 1U) *
                sizeof(session->character_controllers[0]));
    }
    --session->character_controller_count;
    session->character_controllers[session->character_controller_count] =
        (sandbox3d_play_character_controller_config){0};
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_physics_mode(sandbox3d_play_session* s,sandbox3d_play_physics_mode mode)
{
    if (!s || s->state!=SANDBOX3D_PLAY_SESSION_STOPPED ||
        mode<SANDBOX3D_PLAY_PHYSICS_INHERIT || mode>SANDBOX3D_PLAY_PHYSICS_ANGULAR)
        return HENKA_ERROR_INVALID_ARGUMENT;
    s->physics_mode=mode;return HENKA_SUCCESS;
}

static henka_result sandbox3d_play_validate_colliders(const sandbox3d_play_session* s,
    const sandbox3d_play_collider_override* values,size_t count)
{
    if ((!values && count) || count>SANDBOX3D_PLAY_MAX_COLLIDER_OVERRIDES) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
    {
        const sandbox3d_play_collider_override* v=&values[i];
        if (v->collider.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX && v->collider.shape!=HENKA_PHYSICS_SHAPE_COMPOUND)
            return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t k=0;k<i;++k) if (values[k].document_id==v->document_id) return HENKA_ERROR_INVALID_ARGUMENT;
        henka_scene_document_object object;
        if(sandbox3d_scene_document_bridge_get_runtime_object(s->bridge,v->document_id,&object)!=HENKA_SUCCESS ||
            object.hinged_door.enabled) return HENKA_ERROR_INVALID_ARGUMENT;
        henka_physics_body_desc body;
        henka_result r=sandbox3d_scene_document_bridge_make_physics_body_desc(s->bridge,v->document_id,&body);
        if (r!=HENKA_SUCCESS) return r;
        henka_physics_collider_desc geometry=v->collider;
        geometry.layer=body.collider.layer;geometry.mask=body.collider.mask;
        geometry.is_trigger=body.collider.is_trigger;
        r=henka_physics_collider_validate(geometry,body.transform);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_collider_overrides(sandbox3d_play_session* s,
    const sandbox3d_play_collider_override* values,size_t count)
{
    if (!s || s->state!=SANDBOX3D_PLAY_SESSION_STOPPED) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result r=sandbox3d_play_validate_colliders(s,values,count);
    if (r!=HENKA_SUCCESS) return r;
    if (count) memmove(s->collider_overrides,values,count*sizeof(*values));
    s->collider_override_count=count;return HENKA_SUCCESS;
}

static bool sandbox3d_play_endpoint(const sandbox3d_play_session* s,henka_scene_document_id id,bool* dynamic)
{
    henka_scene_document_object object;
    if (sandbox3d_scene_document_bridge_get_runtime_object(s->bridge,id,&object)!=HENKA_SUCCESS||object.hinged_door.enabled) return false;
    if (object.character_controller.enabled || sandbox3d_play_session_find_character_controller(s,id)!=SIZE_MAX)
    {*dynamic=true;return !object.physics.enabled;}
    *dynamic=object.physics.body_type==HENKA_PHYSICS_BODY_DYNAMIC;
    return object.physics.enabled;
}

static henka_result sandbox3d_play_validate_joints(const sandbox3d_play_session* s,
    const sandbox3d_play_joint_config* values,size_t count)
{
    if ((!values && count) || count>HENKA_PHYSICS_MAX_JOINTS) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
    {
        const sandbox3d_play_joint_config* v=&values[i];
        bool a,b;
        if (v->document_a==v->document_b || v->joint.body_a || v->joint.body_b ||
            !sandbox3d_play_endpoint(s,v->document_a,&a) || !sandbox3d_play_endpoint(s,v->document_b,&b) || (!a && !b))
            return HENKA_ERROR_INVALID_ARGUMENT;
        henka_physics_joint_desc desc=v->joint;desc.body_a=1;desc.body_b=2;
        const henka_result r=henka_physics_joint_validate_desc(&desc);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_joints(sandbox3d_play_session* s,
    const sandbox3d_play_joint_config* values,size_t count)
{
    if (!s || s->state!=SANDBOX3D_PLAY_SESSION_STOPPED) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result r=sandbox3d_play_validate_joints(s,values,count);
    if (r!=HENKA_SUCCESS) return r;
    if (count) memmove(s->joints,values,count*sizeof(*values));
    s->joint_count=count;return HENKA_SUCCESS;
}

static henka_result sandbox3d_play_materialize_joints(sandbox3d_play_session* s)
{
    for (size_t i=0;i<s->joint_count;++i)
    {
        const sandbox3d_play_joint_config* v=&s->joints[i];
        const size_t a=sandbox3d_play_session_find_snapshot(s,v->document_a);
        const size_t b=sandbox3d_play_session_find_snapshot(s,v->document_b);
        if (a==SIZE_MAX || b==SIZE_MAX || !s->snapshots[a].body || !s->snapshots[b].body)
            return HENKA_ERROR_INVALID_STATE;
        henka_physics_joint_desc desc=v->joint;
        desc.body_a=s->snapshots[a].body;desc.body_b=s->snapshots[b].body;
        henka_physics_joint_id runtime;
        const henka_result r=henka_physics_joint_create(s->physics_world,&desc,&runtime);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_start(sandbox3d_play_session* session)
{
    size_t index;
    henka_result result;
    size_t binding_count;
    if (session == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (session->state != SANDBOX3D_PLAY_SESSION_STOPPED)
    {
        session->last_error = HENKA_ERROR_INVALID_ARGUMENT;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (session->activation==UINT64_MAX) return HENKA_ERROR_NUMERIC_RANGE;
    session->last_collider_failure_document_id=HENKA_INVALID_SCENE_DOCUMENT_ID;
    result=sandbox3d_play_validate_colliders(session,session->collider_overrides,session->collider_override_count);
    if (result==HENKA_SUCCESS) result=sandbox3d_play_validate_joints(session,session->joints,session->joint_count);
    if (result!=HENKA_SUCCESS) {session->last_error=result;return result;}
    binding_count = sandbox3d_scene_document_bridge_get_binding_count(session->bridge);
    /* Reserve both parallel arrays before locking Edit or mutating any
     * runtime body. Allocation failure keeps the old stopped snapshot
     * storage and all authored/runtime state intact. */
    if(binding_count>session->snapshot_capacity)
    {
        size_t cap,bytes,audio_bytes;
        if(!henka_checked_array_capacity(session->snapshot_capacity,binding_count,8U,
            sizeof(*session->snapshots),HENKA_SCENE_ENTITY_SLOT_CAPACITY,&cap)||
           !henka_checked_size_multiply(cap,sizeof(*session->snapshots),&bytes)||
           !henka_checked_size_multiply(cap,sizeof(*session->audio_emitters),&audio_bytes))
        {session->last_error=HENKA_ERROR_LIMIT;return session->last_error;}
        sandbox3d_play_snapshot* snapshots=henka_calloc(1U,bytes);
        henka_audio_emitter** emitters=henka_calloc(1U,audio_bytes);
        if(!snapshots||!emitters)
        {
            henka_free(snapshots);henka_free(emitters);
            session->last_error=HENKA_ERROR_OUT_OF_MEMORY;return session->last_error;
        }
        henka_free(session->snapshots);henka_free(session->audio_emitters);
        session->snapshot_capacity=cap;session->snapshots=snapshots;session->audio_emitters=emitters;
    }
    if (sandbox3d_scene_document_bridge_begin_play(session->bridge) != HENKA_SUCCESS)
    {
        session->last_error = HENKA_ERROR_INVALID_ARGUMENT;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    session->snapshot_count = 0U;
    session->last_error = HENKA_SUCCESS;
    session->frame_index = 0U;
    result=sandbox3d_play_prepare_weather(session);
    if(result!=HENKA_SUCCESS)return sandbox3d_play_session_abort_start_with_error(session,result);
    result=sandbox3d_play_session_apply_physics_mode(session);
    if (result!=HENKA_SUCCESS) return sandbox3d_play_session_abort_start_with_error(session,result);
    if (session->audio_system != NULL)
    {
        henka_audio_listener listener;
        if (henka_scene_document_get_audio_listener(
                sandbox3d_scene_document_bridge_get_document(session->bridge),
                &listener) != HENKA_SUCCESS ||
            henka_audio_system_set_listener(session->audio_system, listener) != HENKA_SUCCESS)
        {
            return sandbox3d_play_session_abort_start_with_error(
                session, HENKA_ERROR_INVALID_ARGUMENT);
        }
    }
    for (index = 0U; index < binding_count; ++index)
    {
        henka_scene_document_id document_id;
        henka_entity entity;
        henka_scene_document_object object;
        henka_transform transform;
        henka_physics_body_desc body_desc={0};
        henka_physics_body_id body = HENKA_INVALID_PHYSICS_BODY_ID;
        henka_result audio_result;
        henka_scene* scene;
        size_t controller_config_index;
        sandbox3d_play_character_controller_config persisted_controller_config = {0};
        const sandbox3d_play_character_controller_config* controller_config = NULL;
        if (sandbox3d_scene_document_bridge_get_binding_at(
                session->bridge, index, &document_id, &entity) != HENKA_SUCCESS ||
            sandbox3d_scene_document_bridge_get_scene(session->bridge) == NULL ||
            sandbox3d_scene_document_bridge_get_runtime_object(
                session->bridge, document_id, &object) != HENKA_SUCCESS)
        {
            return sandbox3d_play_session_abort_start_with_error(
                session, HENKA_ERROR_INVALID_ARGUMENT);
        }
        if(object.physics.enabled||object.character_controller.enabled||
            sandbox3d_play_session_find_character_controller(session,document_id)!=SIZE_MAX)
        {
            /* A moving root leaf cannot silently drag separately simulated
             * child bodies. Decorative children must have no body authority. */
            henka_scene_document_id parent=object.parent_id;
            while(parent!=HENKA_INVALID_SCENE_DOCUMENT_ID)
            {
                henka_scene_document_object ancestor;
                result=sandbox3d_scene_document_bridge_get_runtime_object(session->bridge,parent,&ancestor);
                if(result!=HENKA_SUCCESS||ancestor.hinged_door.enabled)
                    return sandbox3d_play_session_abort_start_with_error(session,HENKA_ERROR_INVALID_ARGUMENT);
                parent=ancestor.parent_id;
            }
        }
        scene = sandbox3d_scene_document_bridge_get_scene(session->bridge);
        if (henka_scene_get_entity_transform(scene, entity, &transform) != HENKA_SUCCESS)
        {
            return sandbox3d_play_session_abort_start_with_error(
                session, HENKA_ERROR_INVALID_ARGUMENT);
        }
        session->snapshots[session->snapshot_count] = (sandbox3d_play_snapshot){
            document_id,
            entity,
            transform,
            henka_scene_is_entity_visible(scene, entity),
            henka_scene_is_entity_renderer_enabled(scene, entity),
            HENKA_INVALID_PHYSICS_BODY_ID,
            NULL,
            0.0f,{0},transform.position,0.0,0.0};
        ++session->snapshot_count;
        controller_config_index = sandbox3d_play_session_find_character_controller(
            session, document_id);
        if (controller_config_index != SIZE_MAX)
        {
            controller_config = &session->character_controllers[controller_config_index];
        }
        else if (object.character_controller.enabled)
        {
            persisted_controller_config =
                sandbox3d_play_session_character_controller_config_from_object(
                    document_id, &object);
            controller_config = &persisted_controller_config;
        }
        if (controller_config != NULL)
        {
            henka_character_controller* controller = NULL;
            if (object.physics.enabled)
            {
                return sandbox3d_play_session_abort_start_with_error(
                    session, HENKA_ERROR_INVALID_ARGUMENT);
            }
            result = sandbox3d_play_session_make_character_controller(
                session,
                controller_config,
                scene,
                entity,
                transform,
                &controller,
                &body);
            session->snapshots[session->snapshot_count - 1U].character_controller =
                controller;
            if (result != HENKA_SUCCESS)
            {
                return sandbox3d_play_session_abort_start_with_error(session, result);
            }
            session->snapshots[session->snapshot_count - 1U].body = body;
            session->snapshots[session->snapshot_count - 1U].character_controller_max_speed =
                controller_config->max_speed;
        }
        else if (object.physics.enabled)
        {
            const bool native_mesh=object.physics.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
            const henka_result descriptor_result = native_mesh ? HENKA_ERROR_INVALID_ARGUMENT :
                sandbox3d_scene_document_bridge_make_physics_body_desc(
                    session->bridge, document_id, &body_desc);
            if (descriptor_result==HENKA_SUCCESS)
                for (size_t k=0;k<session->collider_override_count;++k)
                    if (session->collider_overrides[k].document_id==document_id)
                    {
                        const henka_physics_collider_desc original=body_desc.collider;
                        body_desc.collider=session->collider_overrides[k].collider;
                        body_desc.collider.layer=original.layer;body_desc.collider.mask=original.mask;
                        body_desc.collider.is_trigger=original.is_trigger;
                        break;
                    }
            const henka_result body_result = native_mesh
                ? sandbox3d_scene_document_bridge_create_native_mesh_body(
                    session->bridge,document_id,session->physics_world,&body)
                : descriptor_result == HENKA_SUCCESS
                ? henka_physics_body_create(
                    session->physics_world, &body_desc, &body)
                : descriptor_result;
            if (body_result != HENKA_SUCCESS)
            {
                /* Preserve the editable legacy document and atomic Play
                 * rollback, but identify the exact failing authored collider.
                 * A generic "invalid argument" cannot guide a scene repair. */
                session->last_collider_failure_document_id=document_id;
                fprintf(stderr,
                    "Project Play collider rejected: document_id=%llu shape=%u result=%s.\n",
                    (unsigned long long)document_id,
                    (unsigned)(descriptor_result==HENKA_SUCCESS ? body_desc.collider.shape : object.physics.shape),
                    henka_result_to_string(body_result));
                return sandbox3d_play_session_abort_start_with_error(
                    session, body_result);
            }
            session->snapshots[session->snapshot_count - 1U].body = body;
        }
        if(object.hinged_door.enabled)
        {
            sandbox3d_play_snapshot* snapshot=&session->snapshots[session->snapshot_count-1U];
            henka_physics_body_state actual;
            result=henka_physics_body_get_state(session->physics_world,snapshot->body,&actual);
            if(result!=HENKA_SUCCESS||actual.collider.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX||
               actual.collider.offset.x!=0||actual.collider.offset.y!=0||actual.collider.offset.z!=0)
                return sandbox3d_play_session_abort_start_with_error(session,HENKA_ERROR_INVALID_ARGUMENT);
            result=sandbox3d_door_motion_prepare(&snapshot->door,&object.hinged_door,actual.transform);
            if(result!=HENKA_SUCCESS)
                return sandbox3d_play_session_abort_start_with_error(session,result);
        }
        if (object.audio.enabled)
        {
            if (session->audio_system == NULL)
            {
                return sandbox3d_play_session_abort_start_with_error(
                    session, HENKA_ERROR_INVALID_ARGUMENT);
            }
            /* The manager indexes engine audio by relative path alone.
             * A project file must use the project-owned emitter loaders so
             * a same-named clip from another root cannot replace it. */
            bool project_audio = false;
            if (session->audio_asset_manager != NULL)
            {
                char* resolved = NULL;
                audio_result = henka_path_probe_confined_file(
                    session->project_root, object.audio.clip_path, &resolved, &project_audio);
                henka_free(resolved);
                if (audio_result != HENKA_SUCCESS)
                    return sandbox3d_play_session_abort_start_with_error(session, audio_result);
            }
            if (session->audio_asset_manager != NULL && !project_audio)
            {
                if (object.audio.streaming)
                {
                    henka_audio_stream* stream = NULL;
                    audio_result = henka_assets_load_audio_stream(
                        session->audio_asset_manager,
                        object.audio.clip_path,
                        &stream);
                    if (audio_result == HENKA_SUCCESS)
                    {
                        audio_result = henka_audio_emitter_create_with_stream(
                            session->audio_system,
                            scene,
                            entity,
                            stream,
                            &object.audio,
                            &session->audio_emitters[
                                session->snapshot_count - 1U]);
                    }
                }
                else
                {
                    henka_audio_clip* clip = NULL;
                    audio_result = henka_assets_load_audio_clip(
                        session->audio_asset_manager,
                        object.audio.clip_path,
                        &clip);
                    if (audio_result == HENKA_SUCCESS)
                    {
                        audio_result = henka_audio_emitter_create_with_clip(
                            session->audio_system,
                            scene,
                            entity,
                            clip,
                            &object.audio,
                            &session->audio_emitters[
                                session->snapshot_count - 1U]);
                    }
                }
            }
            else if (object.audio.streaming)
            {
                audio_result = henka_audio_emitter_create_stream(
                    session->audio_system,
                    session->project_root,
                    scene,
                    entity,
                    &object.audio,
                    &session->audio_emitters[
                        session->snapshot_count - 1U]);
            }
            else
            {
                audio_result = henka_audio_emitter_create(
                    session->audio_system,
                    session->project_root,
                    scene,
                    entity,
                    &object.audio,
                    &session->audio_emitters[
                        session->snapshot_count - 1U]);
            }
            if (audio_result != HENKA_SUCCESS)
            {
                fprintf(stderr,"Project Play audio rejected: document_id=%llu streaming=%u result=%s.\n",
                    (unsigned long long)document_id,(unsigned)object.audio.streaming,
                    henka_result_to_string(audio_result));
                return sandbox3d_play_session_abort_start_with_error(
                    session, audio_result);
            }
        }
    }
    if (session->player_controller_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        const size_t at = sandbox3d_play_session_find_snapshot(session, session->player_controller_id);
        if (at == SIZE_MAX || !session->snapshots[at].character_controller)
            return sandbox3d_play_session_abort_start_with_error(session,HENKA_ERROR_INVALID_ARGUMENT);
    }
    result=sandbox3d_billiards_prepare(session);
    if(result!=HENKA_SUCCESS)return sandbox3d_play_session_abort_start_with_error(session,result);
    result=sandbox3d_air_hockey_prepare(session);
    if(result==HENKA_SUCCESS)result=sandbox3d_foosball_prepare(session);
    if(result!=HENKA_SUCCESS)return sandbox3d_play_session_abort_start_with_error(session,result);
    result=sandbox3d_play_materialize_joints(session);
    if (result!=HENKA_SUCCESS) return sandbox3d_play_session_abort_start_with_error(session,result);
    /* All physical obstacles now exist. Restore only validated persisted
     * TRUE receipts; no callback or persistent mutation during startup. */
    for(size_t i=0;i<session->door_state_count;++i)
    {
        const sandbox3d_door_state_binding* binding=&session->door_states[i];
        bool open=false,present=false;
        result=sandbox3d_play_door_state_read(session,binding,&open,&present);
        if(result!=HENKA_SUCCESS)return sandbox3d_play_session_abort_start_with_error(session,result);
        if(!open)continue;
        const size_t at=sandbox3d_play_session_find_snapshot(session,binding->door_id);
        if(at==SIZE_MAX||!session->snapshots[at].door.enabled)
            return sandbox3d_play_session_abort_start_with_error(session,HENKA_ERROR_INVALID_STATE);
        sandbox3d_play_snapshot* snapshot=&session->snapshots[at];
        henka_physics_sweep_hit hit;
        result=henka_physics_body_try_rotate_about_point(session->physics_world,snapshot->body,
            snapshot->door.pivot,snapshot->door.rotation,&hit);
        if(result==HENKA_SUCCESS&&hit.hit)result=HENKA_ERROR_INVALID_STATE;
        if(result!=HENKA_SUCCESS)return sandbox3d_play_session_abort_start_with_error(session,result);
        snapshot->door.elapsed_ticks=snapshot->door.duration_ticks;snapshot->door.completed=true;
    }

    {
        henka_script_behavior_batch_report report;
        result = sandbox3d_play_session_bind_script_host(session);
        if (result == HENKA_SUCCESS)
        {
            result = henka_scene_behavior_runtime_create_with_host(
            sandbox3d_scene_document_bridge_get_document(session->bridge),
            session->project_root,
            0U,
            session->script_host,
            &session->behavior_runtime);
        }
        if (result == HENKA_SUCCESS)
        {
            result = henka_scene_behavior_runtime_dispatch(
                session->behavior_runtime,
                HENKA_SCRIPT_LIFECYCLE_CREATE,
                0.0f,
                session->frame_index,
                &report);
        }
        if (result == HENKA_SUCCESS)
        {
            result = henka_scene_behavior_runtime_dispatch(
                session->behavior_runtime,
                HENKA_SCRIPT_LIFECYCLE_START,
                0.0f,
                session->frame_index,
                &report);
        }
        if (result == HENKA_SUCCESS)
        {
            result = henka_scene_behavior_runtime_dispatch_events(
                session->behavior_runtime,
                &report);
        }
        if (result != HENKA_SUCCESS)
        {
            return sandbox3d_play_session_abort_start_with_error(session, result);
        }
    }
    ++session->activation;
    session->state = SANDBOX3D_PLAY_SESSION_RUNNING;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_pause(sandbox3d_play_session* session)
{
    henka_result result;
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_RUNNING)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_play_session_set_audio_paused(session, true);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    session->state = SANDBOX3D_PLAY_SESSION_PAUSED;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_resume(sandbox3d_play_session* session)
{
    henka_result result;
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_PAUSED)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_play_session_set_audio_paused(session, false);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    session->state = SANDBOX3D_PLAY_SESSION_RUNNING;
    return HENKA_SUCCESS;
}

static bool sandbox3d_play_session_input_is_down(
    const sandbox3d_play_session* session,
    henka_input_action action)
{
    return session != NULL && session->input_query != NULL &&
        session->input_query(session->input_user_data, (uint32_t)action);
}

static henka_result sandbox3d_play_session_prepare_character_controllers(
    sandbox3d_play_session* session)
{
    size_t index;
    if (session == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < session->snapshot_count; ++index)
    {
        sandbox3d_play_snapshot* snapshot = &session->snapshots[index];
        double direction_x;
        double direction_z;
        double direction_length;
        henka_vec3 desired_velocity;
        henka_result result;
        if (snapshot->character_controller == NULL)
        {
            continue;
        }
        if (session->player_controller_id != HENKA_INVALID_SCENE_DOCUMENT_ID &&
            snapshot->document_id != session->player_controller_id)
        {
            result = henka_character_controller_prepare_step(snapshot->character_controller);
            if (result != HENKA_SUCCESS) return result;
            continue;
        }
        direction_x = (sandbox3d_play_session_input_is_down(
                session, HENKA_INPUT_ACTION_MOVE_RIGHT) ? 1.0 : 0.0) -
            (sandbox3d_play_session_input_is_down(
                session, HENKA_INPUT_ACTION_MOVE_LEFT) ? 1.0 : 0.0);
        direction_z = (sandbox3d_play_session_input_is_down(
                session, HENKA_INPUT_ACTION_MOVE_BACK) ? 1.0 : 0.0) -
            (sandbox3d_play_session_input_is_down(
                session, HENKA_INPUT_ACTION_MOVE_FORWARD) ? 1.0 : 0.0);
        /* Digital actions take precedence when held. Mapped analog input
         * applies only to the explicitly owned player, never other actors. */
        if (session->player_controller_id != HENKA_INVALID_SCENE_DOCUMENT_ID &&
            direction_x == 0.0 && direction_z == 0.0)
        {
            direction_x = (double)session->movement_stick.x;
            direction_z = (double)session->movement_stick.y;
        }
        direction_length = hypot(direction_x, direction_z);
        if (!isfinite(direction_length))
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
        if (direction_length > 1.0)
        {
            direction_x /= direction_length;
            direction_z /= direction_length;
        }
        if (session->player_controller_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
        {
            henka_camera camera = {0};
            result = henka_scene_get_camera(sandbox3d_scene_document_bridge_get_scene(session->bridge), &camera);
            if (result != HENKA_SUCCESS || !isfinite(camera.yaw_radians))
                return result == HENKA_SUCCESS ? HENKA_ERROR_NUMERIC_RANGE : result;
            const double c = cos(camera.yaw_radians), s = sin(camera.yaw_radians);
            const double x = -s * direction_x - c * direction_z;
            direction_z = c * direction_x - s * direction_z;
            direction_x = x;
        }
        desired_velocity = (henka_vec3){
            (float)(direction_x * (double)snapshot->character_controller_max_speed),
            0.0f,
            (float)(direction_z * (double)snapshot->character_controller_max_speed)};
        result = henka_character_controller_set_planar_velocity(
            snapshot->character_controller, desired_velocity);
        if (result == HENKA_SUCCESS &&
            (sandbox3d_play_session_input_is_down(session,HENKA_INPUT_ACTION_MOVE_UP)||
             (session->player_controller_id!=HENKA_INVALID_SCENE_DOCUMENT_ID&&session->gamepad_jump)))
        {
            result = henka_character_controller_queue_jump(
                snapshot->character_controller);
        }
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        result = henka_character_controller_prepare_step(
            snapshot->character_controller);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_play_session_sync_character_controllers(
    sandbox3d_play_session* session)
{
    size_t index;
    if (session == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < session->snapshot_count; ++index)
    {
        if (session->snapshots[index].character_controller != NULL)
        {
            const henka_result result = henka_character_controller_sync_after_step(
                session->snapshots[index].character_controller);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
            sandbox3d_play_snapshot* snapshot=&session->snapshots[index];
            henka_character_controller_state state;
            const henka_result read=henka_character_controller_get_state(snapshot->character_controller,&state);
            if (read!=HENKA_SUCCESS) return read;
            const henka_vec3 p=state.transform.position;
            const henka_vec3 previous=snapshot->last_ground_sample;
            /* Measure horizontal travel after collision resolution. Vertical
             * snapping and airborne motion never generate a walking stride. */
            henka_vec3 carry;
            const henka_result transport = henka_character_controller_get_planar_carry(
                snapshot->character_controller, &carry);
            if (transport != HENKA_SUCCESS) return transport;
            const double dx = (double)p.x - previous.x - carry.x;
            const double dz = (double)p.z - previous.z - carry.z;
            snapshot->grounded_distance=state.grounded ? hypot(dx,dz) : 0.0;
            if (snapshot->grounded_distance>0.0)
                snapshot->travel_heading=atan2(dx,-dz);
            snapshot->last_ground_sample=p;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_play_session_advance_doors(sandbox3d_play_session* session)
{
    for(size_t i=0;i<session->snapshot_count;++i)
    {
        sandbox3d_play_snapshot* snapshot=&session->snapshots[i];
        bool finished;
        henka_result r=sandbox3d_door_motion_advance(&snapshot->door,session->physics_world,
            snapshot->body,&finished);
        if(r!=HENKA_SUCCESS)return r;
        if(finished)
        {
            const sandbox3d_door_state_binding* binding=sandbox3d_play_door_state(session,snapshot->document_id);
            if(binding)
            {
                bool open=false,present=false;
                r=sandbox3d_play_door_state_read(session,binding,&open,&present);
                if(r!=HENKA_SUCCESS||!present||open)return HENKA_ERROR_INVALID_STATE;
                /* Reservation before motion ensures this existing typed slot
                 * replacement cannot allocate or consume capacity. */
                r=henka_script_state_store_set(session->project_state_store,binding->project,binding->key,
                    (henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_BOOL,.as.boolean=true});
                if(r!=HENKA_SUCCESS)return r;
            }
            henka_script_behavior_batch_report report;
            /* Marked complete before dispatch; never repeat a consumed callback. */
            r=henka_scene_behavior_runtime_dispatch_signal_for_entity(session->behavior_runtime,
                snapshot->document_id,HENKA_SCRIPT_LIFECYCLE_INTERACT,
                SANDBOX3D_PLAY_SESSION_FIXED_DELTA_SECONDS,session->frame_index,0U,
                snapshot->door.actor_id,snapshot->door.actor_id,
                (uint32_t)HENKA_INTERACTION_RESULT_AVAILABLE,&report);
            if(r!=HENKA_SUCCESS)return r;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_play_session_run_fixed_tick(
    sandbox3d_play_session* session)
{
    henka_script_behavior_batch_report report;
    if(session->frame_index==UINT64_MAX||
        (session->weather_track&&!sandbox3d_play_weather_clock_admitted(
            sandbox3d_scene_document_bridge_get_scene(session->bridge))))
    {
        const henka_result failure=session->frame_index==UINT64_MAX?HENKA_ERROR_NUMERIC_RANGE:HENKA_ERROR_INVALID_STATE;
        sandbox3d_play_session_pause_for_failure(session,failure);
        return failure;
    }
    henka_result result = henka_scene_behavior_runtime_dispatch(
        session->behavior_runtime,
        HENKA_SCRIPT_LIFECYCLE_UPDATE,
        SANDBOX3D_PLAY_SESSION_FIXED_DELTA_SECONDS,
        session->frame_index,
        &report);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_behavior_runtime_dispatch_events(
            session->behavior_runtime,
            &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_behavior_runtime_dispatch(
            session->behavior_runtime,
            HENKA_SCRIPT_LIFECYCLE_FIXED_UPDATE,
            SANDBOX3D_PLAY_SESSION_FIXED_DELTA_SECONDS,
            session->frame_index,
            &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_behavior_runtime_dispatch_events(
            session->behavior_runtime,
            &report);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_play_session_prepare_character_controllers(session);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_physics_world_step_fixed(session->physics_world);
    }
    if (result==HENKA_SUCCESS)result=sandbox3d_billiards_observe(session);
    if (result==HENKA_SUCCESS)result=sandbox3d_air_hockey_observe(session);
    if (result==HENKA_SUCCESS)result=sandbox3d_foosball_observe(session);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_play_session_sync_character_controllers(session);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_play_session_advance_doors(session);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_play_session_dispatch_physics_events(session);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_behavior_runtime_dispatch_events(
            session->behavior_runtime,
            &report);
    }
    if(result==HENKA_SUCCESS)
    {
        /* One bounded deterministic weather advance on the isolated Play
         * scene. Paused sessions only advance via explicit fixed Step. The
         * authored editing scene and HSCN baseline are never modified. */
        result=sandbox3d_play_advance_weather(session);
    }
    if (result != HENKA_SUCCESS)
    {
        session->state = SANDBOX3D_PLAY_SESSION_PAUSED_ERROR;
        session->last_error = result;
    }
    else
    {
        ++session->frame_index;
    }
    return result;
}

void sandbox3d_play_session_pause_for_failure(sandbox3d_play_session* session,henka_result failure)
{
    if (!session || failure==HENKA_SUCCESS ||
        (session->state!=SANDBOX3D_PLAY_SESSION_RUNNING &&
         session->state!=SANDBOX3D_PLAY_SESSION_PAUSED &&
         session->state!=SANDBOX3D_PLAY_SESSION_PAUSED_ERROR)) return;
    (void)sandbox3d_play_session_set_audio_paused(session,true);
    session->state=SANDBOX3D_PLAY_SESSION_PAUSED_ERROR;
    session->last_error=failure;
}

henka_result sandbox3d_play_session_tick(sandbox3d_play_session* session)
{
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_RUNNING)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_play_session_run_fixed_tick(session);
}

henka_result sandbox3d_play_session_step_fixed(sandbox3d_play_session* session)
{
    if (session == NULL || session->state != SANDBOX3D_PLAY_SESSION_PAUSED)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_play_session_run_fixed_tick(session);
}

henka_result sandbox3d_play_session_reload_behavior(
    sandbox3d_play_session* session,
    henka_scene_document_id document_id,
    henka_scene_document_behavior_id behavior_id,
    henka_script_source_diagnostic* out_diagnostic)
{
    henka_scene_document_object object;
    size_t behavior_index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    if (out_diagnostic != NULL)
    {
        memset(out_diagnostic, 0, sizeof(*out_diagnostic));
        out_diagnostic->result = HENKA_ERROR_INVALID_ARGUMENT;
        (void)snprintf(
            out_diagnostic->message,
            sizeof(out_diagnostic->message),
            "Behavior reload rejected");
    }
    if (session == NULL ||
        (session->state != SANDBOX3D_PLAY_SESSION_RUNNING &&
         session->state != SANDBOX3D_PLAY_SESSION_PAUSED) ||
        session->behavior_runtime == NULL ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        behavior_id == HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID ||
        sandbox3d_scene_document_bridge_get_runtime_object(
            session->bridge, document_id, &object) != HENKA_SUCCESS)
    {
        return result;
    }
    for (behavior_index = 0U;
         behavior_index < object.behavior_count;
         ++behavior_index)
    {
        if (object.behaviors[behavior_index].id != behavior_id)
        {
            continue;
        }
        result = henka_scene_behavior_runtime_reload_behavior_with_diagnostic(
            session->behavior_runtime,
            session->project_root,
            &object.behaviors[behavior_index],
            object.id,
            out_diagnostic);
        break;
    }
    if (out_diagnostic != NULL)
    {
        out_diagnostic->result = result;
        if (result == HENKA_SUCCESS)
        {
            out_diagnostic->message[0] = '\0';
        }
        else if (out_diagnostic->message[0] == '\0')
        {
            (void)snprintf(
                out_diagnostic->message,
                sizeof(out_diagnostic->message),
                "Behavior reload rejected (%d)",
                (int)result);
        }
    }
    return result;
}

henka_result sandbox3d_play_session_stop(sandbox3d_play_session* session)
{
    henka_result destroy_script_result;
    henka_result script_result;
    henka_result restore_result;
    henka_result body_result;
    henka_result end_result;
    henka_result result;
    if (session == NULL || session->state == SANDBOX3D_PLAY_SESSION_STOPPED)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    session->movement_stick=(henka_vec2){0.0f,0.0f};
    session->gamepad_jump=false;

    /* Cleanup is deliberately attempted in full even if authored-state
     * restoration fails. Play scenes may be discarded by the coordinator, so
     * physics bodies and the bridge lock must not retain references into a
     * scene that is about to be released. */
    destroy_script_result = session->behavior_runtime == NULL
        ? HENKA_SUCCESS
        : henka_scene_behavior_runtime_dispatch(
            session->behavior_runtime,
            HENKA_SCRIPT_LIFECYCLE_DESTROY,
            0.0f,
            session->frame_index,
            &(henka_script_behavior_batch_report){0});
    script_result = session->behavior_runtime == NULL
        ? HENKA_SUCCESS
        : henka_scene_behavior_runtime_dispatch(
            session->behavior_runtime,
            HENKA_SCRIPT_LIFECYCLE_STOP,
            0.0f,
            session->frame_index,
            &(henka_script_behavior_batch_report){0});
    if (session->behavior_runtime != NULL)
    {
        henka_scene_behavior_runtime_destroy(session->behavior_runtime);
        session->behavior_runtime = NULL;
    }
    if (session->script_host != NULL)
    {
        henka_script_host_destroy(session->script_host);
        session->script_host = NULL;
    }
    const henka_result recreation_result=destroy_script_result==HENKA_SUCCESS&&script_result==HENKA_SUCCESS&&
        (session->state==SANDBOX3D_PLAY_SESSION_RUNNING||session->state==SANDBOX3D_PLAY_SESSION_PAUSED)
        ?sandbox3d_save_native_recreation(session):HENKA_SUCCESS;
    sandbox3d_air_hockey_retire(session);
    sandbox3d_foosball_retire(session);
    sandbox3d_play_session_destroy_audio_emitters(session);
    henka_result checkpoint_result=HENKA_SUCCESS;
    if(session->weather_track&&session->script_state_store&&recreation_result==HENKA_SUCCESS&&
        destroy_script_result==HENKA_SUCCESS&&script_result==HENKA_SUCCESS&&
        (session->state==SANDBOX3D_PLAY_SESSION_RUNNING||session->state==SANDBOX3D_PLAY_SESSION_PAUSED))
    {
        session->weather_checkpoint.tick=session->weather_player.tick;
        session->weather_checkpoint.sub_tick_numerator=session->weather_remainder;
        checkpoint_result=henka_script_state_store_set_weather_checkpoint(session->script_state_store,
            &session->weather_checkpoint);
    }
    const henka_result weather_result=sandbox3d_play_release_weather(session);
    restore_result = sandbox3d_play_session_restore_scene(session);
    body_result = sandbox3d_play_session_destroy_bodies(session);
    const henka_result mode_result=body_result==HENKA_SUCCESS?
        sandbox3d_play_session_restore_physics_mode(session):HENKA_SUCCESS;
    end_result = body_result == HENKA_SUCCESS &&
        sandbox3d_scene_document_bridge_is_play_locked(session->bridge)
        ? sandbox3d_scene_document_bridge_end_play(session->bridge)
        : HENKA_SUCCESS;
    result = destroy_script_result != HENKA_SUCCESS ? destroy_script_result
        : script_result != HENKA_SUCCESS ? script_result
        : recreation_result != HENKA_SUCCESS ? recreation_result
        : checkpoint_result != HENKA_SUCCESS ? checkpoint_result
        : weather_result != HENKA_SUCCESS ? weather_result
        : restore_result != HENKA_SUCCESS ? restore_result
        : body_result != HENKA_SUCCESS ? body_result : mode_result != HENKA_SUCCESS ? mode_result : end_result;
    if (result == HENKA_SUCCESS)
    {
        for (size_t index = 0U; index < session->snapshot_count; ++index)
        {
            sandbox3d_play_session_clear_snapshot(&session->snapshots[index]);
        }
        session->snapshot_count = 0U;
    }
    if (result != HENKA_SUCCESS)
    {
        session->last_error = result;
        session->state = SANDBOX3D_PLAY_SESSION_FAILED;
        return result;
    }
    session->last_error = HENKA_SUCCESS;
    session->state = SANDBOX3D_PLAY_SESSION_STOPPED;
    return HENKA_SUCCESS;
}

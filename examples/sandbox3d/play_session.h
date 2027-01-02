#ifndef SANDBOX3D_PLAY_SESSION_H
#define SANDBOX3D_PLAY_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "door_state_binding.h"
#include "billiards_binding.h"
#include "air_hockey_binding.h"
#include "foosball_binding.h"
#include "scene_document_bridge.h"

#include <henka/dialogue.h>
#include <henka/skeletal_player.h>
#include <henka/scene_behavior_runtime.h>
#include <henka/math.h>
#include <henka/assets.h>
#include <henka/audio.h>
#include <henka/script.h>
#include <henka/script_source.h>

#define SANDBOX3D_PLAY_TICKS_PER_SECOND 60U

typedef struct sandbox3d_play_session sandbox3d_play_session;
typedef bool (*sandbox3d_play_input_query)(
    void* user_data,
    uint32_t action_id);

typedef enum sandbox3d_play_session_state
{
    SANDBOX3D_PLAY_SESSION_STOPPED = 0,
    SANDBOX3D_PLAY_SESSION_RUNNING,
    SANDBOX3D_PLAY_SESSION_PAUSED,
    SANDBOX3D_PLAY_SESSION_PAUSED_ERROR,
    SANDBOX3D_PLAY_SESSION_FAILED
} sandbox3d_play_session_state;

/* Runtime Play configuration for one real, bridge-bound scene object. The
 * configuration is copied into the stopped session and does not retain caller
 * memory. It is mutually exclusive with the object's authored generic
 * physics component; the controller creates and owns its dynamic capsule
 * body for the Play session. Persisted controller authoring remains a
 * separate Scene Document capability. */
typedef struct sandbox3d_play_character_controller_config
{
    henka_scene_document_id document_id;
    float radius;
    float half_height;
    float max_speed;
    float jump_speed;
    float acceleration;
    float deceleration;
    float air_control;
    float slope_limit_degrees;
    uint32_t layer;
    uint32_t mask;
    float step_height,ground_snap;
    bool tangent_slopes;
} sandbox3d_play_character_controller_config;

typedef enum sandbox3d_play_physics_mode
{
    SANDBOX3D_PLAY_PHYSICS_INHERIT=0,
    SANDBOX3D_PLAY_PHYSICS_TRANSLATION,
    SANDBOX3D_PLAY_PHYSICS_ANGULAR
} sandbox3d_play_physics_mode;

#define SANDBOX3D_PLAY_MAX_COLLIDER_OVERRIDES 64U
typedef struct sandbox3d_play_collider_override
{
    henka_scene_document_id document_id;
    henka_physics_collider_desc collider;
} sandbox3d_play_collider_override;

typedef struct sandbox3d_play_joint_config
{
    henka_scene_document_id document_a,document_b;
    /* Endpoint body IDs must be zero here. Play resolves stable document
     * identities after materializing the session's actual bodies. */
    henka_physics_joint_desc joint;
} sandbox3d_play_joint_config;

/* Optional native table scope. The binding is copied before Start. The
 * controller uses the existing authoritative interaction and physics world. */
henka_result sandbox3d_billiards_validate_binding(const henka_scene_document* document,
    const sandbox3d_billiards_binding* binding);
henka_result sandbox3d_play_session_set_billiards(sandbox3d_play_session* session,
    const sandbox3d_billiards_binding* binding);
henka_result sandbox3d_play_session_billiards_open(sandbox3d_play_session* session,
    henka_ray ray,henka_scene_document_id actor);
henka_result sandbox3d_play_session_billiards_close(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_billiards_get_view(const sandbox3d_play_session* session,
    sandbox3d_billiards_view* out);
henka_result sandbox3d_play_session_billiards_shoot(sandbox3d_play_session* session,
    henka_vec3 direction,float power);
henka_result sandbox3d_play_session_billiards_respot(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_billiards_new_rack(sandbox3d_play_session* owner);
henka_result sandbox3d_air_hockey_validate_binding(const henka_scene_document* document,
    const sandbox3d_air_hockey_binding* binding);
henka_result sandbox3d_play_session_set_air_hockey(sandbox3d_play_session* session,
    const sandbox3d_air_hockey_binding* binding);
henka_result sandbox3d_play_session_air_hockey_open(sandbox3d_play_session* session,
    henka_ray ray,henka_scene_document_id actor);
henka_result sandbox3d_play_session_air_hockey_close(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_air_hockey_input(sandbox3d_play_session* session,henka_vec2 direction);
henka_result sandbox3d_play_session_air_hockey_reset(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_air_hockey_get_view(const sandbox3d_play_session* session,
    sandbox3d_air_hockey_view* out);
henka_result sandbox3d_foosball_validate_binding(const henka_scene_document* document,const sandbox3d_foosball_binding* binding);
henka_result sandbox3d_play_session_set_foosball(sandbox3d_play_session* session,const sandbox3d_foosball_binding* binding);
henka_result sandbox3d_play_session_foosball_open(sandbox3d_play_session* session,henka_ray ray,henka_scene_document_id actor);
henka_result sandbox3d_play_session_foosball_close(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_foosball_input(sandbox3d_play_session* session,unsigned row,henka_vec2 input);
henka_result sandbox3d_play_session_foosball_serve(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_foosball_reset(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_foosball_get_view(const sandbox3d_play_session* session,sandbox3d_foosball_view* out);


henka_result sandbox3d_play_session_create(
    sandbox3d_scene_document_bridge* bridge,
    henka_physics_world* physics_world,
    sandbox3d_play_session** out_session);
henka_result sandbox3d_play_session_create_with_project_root(
    sandbox3d_scene_document_bridge* bridge,
    henka_physics_world* physics_world,
    const char* project_root,
    sandbox3d_play_session** out_session);
/* The state store is borrowed by the session and must outlive the session.
 * It may be replaced only while stopped; Play never saves or destroys it. */
henka_result sandbox3d_play_session_set_script_state_store(
    sandbox3d_play_session* session,
    henka_script_state_store* store);
henka_result sandbox3d_play_session_set_project_state(sandbox3d_play_session* session,
    henka_script_state_store* store,const henka_script_project_state_grant* grants,size_t count);
/* Borrowed validated native-owned project Boolean declarations. */
henka_result sandbox3d_play_session_set_door_states(sandbox3d_play_session* session,
    const sandbox3d_door_state_binding* bindings,size_t count);

/* The audio system is borrowed and must outlive the session. Play instantiates
 * persisted emitters only when this system is configured; enabled authored
 * Audio therefore fails closed instead of being silently omitted. */
henka_result sandbox3d_play_session_set_audio_system(
    sandbox3d_play_session* session,
    henka_audio_system* audio_system);
/* The asset manager is borrowed and must outlive the session and every
 * manager-owned Audio clip used by its Play emitters. */
henka_result sandbox3d_play_session_set_audio_asset_manager(
    sandbox3d_play_session* session,
    henka_asset_manager* asset_manager);
/* The input query is borrowed and remains owned by the caller.  The observer
 * position is copied into the session; both values are used only by the
 * isolated Play world and may be refreshed while it is running. */
henka_result sandbox3d_play_session_set_input_context(
    sandbox3d_play_session* session,
    sandbox3d_play_input_query input_query,
    void* input_user_data,
    henka_vec3 observer_position);
/* A conditioned movement stick is copied with the admitted input context.
 * Non-finite or non-unit-disc input is rejected without changing context.
 * The legacy setter above supplies a neutral stick. */
henka_result sandbox3d_play_session_set_input_context_with_stick(
    sandbox3d_play_session* session,
    sandbox3d_play_input_query input_query,
    void* input_user_data,
    henka_vec3 observer_position, henka_vec2 movement_stick, bool gamepad_jump);
/* Explicit opt-in: one authored root controller receives camera-relative input.
 * ID zero retains historical free-fly/world-relative behavior. */
henka_result sandbox3d_play_session_set_player_controller(
    sandbox3d_play_session* session, henka_scene_document_id id, float eye_height);
/* Resolved physics motion, never requested input. Forward and right use
 * the same yaw basis as movement for the player and world axes otherwise.
 * Speed is uncapped, in world units per second. Velocity includes transport.
 * Grounded distance and travel heading exclude kinematic support carry. */
typedef struct sandbox3d_character_motion
{
    henka_vec3 velocity;
    henka_vec3 ground_normal;
    double forward_speed;
    double right_speed;
    double planar_speed;
    double grounded_distance;
    double travel_heading;
    uint64_t fixed_tick;
    bool grounded;
} sandbox3d_character_motion;

henka_result sandbox3d_play_session_get_character_motion(
    const sandbox3d_play_session* session,henka_scene_document_id id,
    sandbox3d_character_motion* out);

/* One clock per activated controller. Bind after activation or a hard cut.
 * Supply the distance in world units per loop for stride clips and zero
 * for ordinary timed clips. Advance exactly once per completed fixed tick.
 * The caller owns the player, clips and output pose. */
typedef struct sandbox3d_stride_clock
{
    const sandbox3d_play_session* owner;
    uint64_t activation;
    henka_scene_document_id actor;
    uint64_t fixed_tick;
    double active_fraction;
    double incoming_fraction;
} sandbox3d_stride_clock;

henka_result sandbox3d_play_session_bind_stride(const sandbox3d_play_session* session,
    henka_scene_document_id actor,sandbox3d_stride_clock* clock);
henka_result sandbox3d_play_session_advance_stride(const sandbox3d_play_session* session,
    sandbox3d_stride_clock* clock,henka_skeletal_player* player,
    double active_distance,double incoming_distance,henka_skeleton_pose* out);

/* Unbound returns ID zero and preserves the caller eye (legacy camera).
 * Failure also preserves the eye and clears the returned ID. */
henka_result sandbox3d_play_session_get_player_eye(
    const sandbox3d_play_session* session, henka_scene_document_id* out_id,
    henka_vec3* out_eye);
/* Read-only spawn gate on an already started, isolated candidate world.
 * Reject a solid initial penetration and unsupported collision queries. */
henka_result sandbox3d_play_session_validate_player_spawn(
    const sandbox3d_play_session* session,henka_scene_document_id expected);
/* One targeted game interaction. Camera-only observers explicitly use an
 * invalid actor ID (zero), never an invented player entity. When an actor is
 * supplied, eligibility uses that actor's live world position and excludes
 * its own bounds. The result contains only a validated available target. */
typedef struct sandbox3d_play_interaction_target
{
    henka_interaction_result result;
    henka_scene_document_id document_id;
    henka_entity runtime_entity;
} sandbox3d_play_interaction_target;
henka_result sandbox3d_play_session_query_interaction(
    const sandbox3d_play_session* session, henka_ray ray,
    henka_scene_document_id actor_id, sandbox3d_play_interaction_target* out_target);
/* For visibility-only polling: AVAILABLE or UNAVAILABLE, never a reason
 * code. The exact action path continues to return every native reason. */
henka_result sandbox3d_play_session_query_available_interaction(
    const sandbox3d_play_session* session,henka_ray ray,
    henka_scene_document_id actor_id,sandbox3d_play_interaction_target* out_target);
/* Dispatch one explicit press command to only the resolved Play target.
 * No eligible target is a successful no-op. No dispatch outside Running. */
henka_result sandbox3d_play_session_interact(
    sandbox3d_play_session* session, henka_ray ray,
    henka_scene_document_id actor_id, sandbox3d_play_interaction_target* out_target);
/* Commit one exact native dialogue consequence in the isolated Play State.
 * A claimed callback failure faults Play; a stale/forged claim never runs. */
henka_result sandbox3d_play_session_dispatch_dialogue(
    sandbox3d_play_session* session,henka_scene_document_id target_id,
    henka_scene_document_id actor_id,const henka_dialogue* dialogue,
    const henka_dialogue_event* event,uint64_t* delivered_revision);

henka_result sandbox3d_play_session_try_automatic_dialogue(
    sandbox3d_play_session* session,henka_scene_document_id target_id,
    henka_scene_document_id actor_id,henka_dialogue* dialogue,uint64_t* delivered_revision,
    const henka_automatic_dialogue_trigger* trigger,henka_dialogue_event* out_event);

/* Installs or replaces one bounded runtime controller override while stopped.
 * The document ID must resolve to a live bridge binding. When no override is
 * installed, Play consumes the value-owned controller configuration authored
 * on the Scene Document object. Input is sampled from
 * MOVE_FORWARD/BACK/LEFT/RIGHT and MOVE_UP is treated as jump through the
 * existing Play input callback. */
henka_result sandbox3d_play_session_set_character_controller(
    sandbox3d_play_session* session,
    const sandbox3d_play_character_controller_config* config);
/* Stopped-only runtime overrides. These are copied by value, revalidated
 * at start, and never written into the Scene Document. Geometry overrides
 * accept only self-contained OBB/compound descriptors and retain authored
 * body material, mass, filters and trigger policy. A zero count clears the
 * corresponding set. Joint endpoints are resolved in Play only. */
henka_result sandbox3d_play_session_set_physics_mode(sandbox3d_play_session* session,sandbox3d_play_physics_mode mode);
henka_result sandbox3d_play_session_set_collider_overrides(sandbox3d_play_session* session,
    const sandbox3d_play_collider_override* values,size_t count);
henka_result sandbox3d_play_session_set_joints(sandbox3d_play_session* session,
    const sandbox3d_play_joint_config* values,size_t count);
henka_result sandbox3d_play_session_clear_character_controller(
    sandbox3d_play_session* session,
    henka_scene_document_id document_id);
void sandbox3d_play_session_destroy(sandbox3d_play_session* session);
sandbox3d_play_session_state sandbox3d_play_session_get_state(
    const sandbox3d_play_session* session);
henka_result sandbox3d_play_session_get_last_error(
    const sandbox3d_play_session* session);
/* Exact document identity of a collider rejected while starting Play.
 * Zero for no collider failure; cleared at the next stopped-state start. */
henka_scene_document_id sandbox3d_play_session_get_last_collider_failure_document_id(
    const sandbox3d_play_session* session);
/* Returns the borrowed Play-only Script Host. It is valid until the session
 * stops and must not be destroyed, retained, or reconfigured by the caller. */
henka_script_host* sandbox3d_play_session_get_script_host(
    const sandbox3d_play_session* session);
typedef struct sandbox3d_play_weather_view {
    bool bound;
    uint64_t tick;
    uint32_t ticks_per_second;
    uint32_t sub_tick_numerator; /* denominator SANDBOX3D_PLAY_TICKS_PER_SECOND */
} sandbox3d_play_weather_view;
henka_result sandbox3d_play_session_get_weather_view(const sandbox3d_play_session* session,
    sandbox3d_play_weather_view* out_view);
/* Verify a restored scene checkpoint against the exact current authored
 * binding and canonical track before publishing restored State. */
henka_result sandbox3d_play_validate_weather_checkpoint(const henka_scene_document* document,
    const char* root,const henka_script_state_store* store);
henka_result sandbox3d_play_session_start(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_pause(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_resume(sandbox3d_play_session* session);
/* Coordinator failure after or before a fixed tick leaves Play paused in
 * error; the caller can stop and restore the untouched authored world. */
void sandbox3d_play_session_pause_for_failure(sandbox3d_play_session* session,henka_result failure);
henka_result sandbox3d_play_session_tick(sandbox3d_play_session* session);
henka_result sandbox3d_play_session_step_fixed(sandbox3d_play_session* session);
/* Reloads one persisted behavior while Play is running or paused. Candidate
 * backend construction and identity validation happen before the live slot is
 * rebound; the existing generation and lifecycle state remain intact on
 * success and every failure path leaves the active backend untouched. */
henka_result sandbox3d_play_session_reload_behavior(
    sandbox3d_play_session* session,
    henka_scene_document_id document_id,
    henka_scene_document_behavior_id behavior_id,
    henka_script_source_diagnostic* out_diagnostic);
/* A failed stop leaves the session in FAILED while retaining any cleanup
 * state that could not be released. Callers may retry after the transient
 * failure is resolved. */
henka_result sandbox3d_play_session_stop(sandbox3d_play_session* session);

#endif

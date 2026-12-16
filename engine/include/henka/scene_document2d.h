#ifndef HENKA_SCENE_DOCUMENT2D_H
#define HENKA_SCENE_DOCUMENT2D_H

#include <henka/scene_document.h>
#include <henka/sprite2d_renderer.h>
#include <henka/physics2d.h>
#include <henka/physics2d_world.h>
#include <henka/script_runtime.h>

typedef struct henka_scene_document2d henka_scene_document2d;
#define HENKA_SCENE_DOCUMENT2D_MAX_TILE_LAYERS HENKA_SCENE_DOCUMENT_MAX_OBJECTS
#define HENKA_SCENE_DOCUMENT2D_MAX_TILE_DRAWS HENKA_SPRITE2D_MAX_DRAWS

/* Build an independent presentation scene from a validated planar document.
 * Requires an authored canonical 2D camera, confined file-backed atlases and
 * sprite/group objects. Tile-layer and passive-animation documents require create_with_root.
 * Rejects 3D sources/materials, enabled audio,
 * interaction, 3D physics/controllers and behavior attachments rather than
 * silently discarding gameplay. Does not project 3D environment settings.
 * Authored player2d settings remain inert in the presentation-only view.
 * The document remains authoritative and unmodified; the existing asset
 * manager owns textures and may retain normal cache entries on failure.
 * *out must initially be NULL; failures leave it unchanged. The projection
 * owns its scene, identity map and sorted deduplicated texture bindings.
 * The manager must outlive it. */
henka_result henka_scene_document2d_create(const henka_scene_document* document,
    henka_asset_manager* assets, henka_camera2d_viewport viewport,
    henka_scene_document2d** out);
/* As above, with document-owned H2TM references resolved beneath a trusted
 * project root matching the asset manager's root. Layers are axis-aligned;
 * decoded sparse storage and presentation snapshots grow with actual contents.
 * Existing scene-object, tile-codec, frame-draw and physics limits still apply.
 * Missing/mismatched assets reject the whole projection. Tile items are
 * immutable presentation snapshots, not runtime physics entities.
 * An optional H2TS reference resolves authored terrain rules and static
 * collision boxes. Total collision count is limited by the existing physics
 * obstacle limit. A missing/mismatched tileset rejects the candidate. */
henka_result henka_scene_document2d_create_with_root(const henka_scene_document* document,
    henka_asset_manager* assets,const char* project_root,henka_camera2d_viewport viewport,
    henka_scene_document2d** out);
/* Release only after any queued sprite frame has completed or been canceled. */
void henka_scene_document2d_destroy(henka_scene_document2d* projection);
const henka_scene* henka_scene_document2d_scene(const henka_scene_document2d* projection);
henka_result henka_scene_document2d_entity(const henka_scene_document2d* projection,
    henka_scene_document_id id, henka_entity* out);
henka_result henka_scene_document2d_object(const henka_scene_document2d* projection,
    henka_entity entity, henka_scene_document_id* out);
const henka_sprite2d_texture_binding* henka_scene_document2d_textures(
    const henka_scene_document2d* projection, size_t* count);
/* Compose canonical sprites, repeat copies, particles, then tile cells. NULL/0
 * measures. On LIMIT only required_count changes; scratch may change on
 * other failures. Stable non-overlapping caller buffers required. */
henka_result henka_scene_document2d_collect(const henka_scene_document2d* projection,
    henka_sprite2d_item* items,size_t capacity,size_t* required_count);
size_t henka_scene_document2d_tile_count(const henka_scene_document2d* projection);
/* Parallax offsets in collected snapshots use the current view relative to
 * the authored camera. They never mutate canonical scene transforms. */
bool henka_scene_document2d_has_parallax(const henka_scene_document2d* projection);
#define HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS 16U
#define HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES 16U
#define HENKA_SCENE_DOCUMENT2D_MAX_GRAPH_FRAMES 65536U
#define HENKA_SCENE_DOCUMENT2D_MAX_GRAPH_TRANSITIONS 16384U
typedef struct henka_document2d_animation_status {
    henka_scene_document_id object;
    uint32_t flags;
    henka_animation2d_state animation;
    henka_animation2d_step_result step;
    uint64_t event_count;
    henka_sprite2d_event event;
} henka_document2d_animation_status;
size_t henka_scene_document2d_animation_count(const henka_scene_document2d* projection);
size_t henka_scene_document2d_graph_count(const henka_scene_document2d* projection);
henka_result henka_scene_document2d_animation_status(const henka_scene_document2d* projection,
    henka_scene_document_id object,henka_document2d_animation_status* out);
/* The presentation tick is explicit; tick zero is the authored reset.
 * No authoring mutations, and no per-tick allocations. The candidate
 * effect geometry is checked before publishing a new tick. Inspection
 * samples all emitters as if activated at tick one; Play owns its own
 * event activation and rejects direct preview seeking. */
bool henka_scene_document2d_has_particles(const henka_scene_document2d* projection);
uint64_t henka_scene_document2d_particle_tick(const henka_scene_document2d* projection);
henka_result henka_scene_document2d_set_particle_tick(henka_scene_document2d* projection,uint64_t tick);
/* Advance/reset the shared inspection effect and animation clock. Direct
 * particle seeking cannot change the clock when graph actors are present.
 * Restore copies an exactly matching prior preview timeline into a freshly
 * built edit candidate; changed graph content rejects the restore. */
henka_result henka_scene_document2d_step_preview(henka_scene_document2d* projection);
henka_result henka_scene_document2d_reset_preview(henka_scene_document2d* projection);
henka_result henka_scene_document2d_restore_preview(henka_scene_document2d* projection,
    const henka_scene_document2d* prior);
/* Borrow the immutable authored lighting snapshot; NULL is unlit. Requires
 * one ambient object when lighting objects exist. Hidden ambient disables
 * the effect; hidden point lights and blockers are omitted. */
const henka_light2d_frame* henka_scene_document2d_lighting(const henka_scene_document2d* projection);
/* Upper bound for stable caller scratch across camera changes. Actual
 * collect/submit counts can vary with repeating backgrounds. */
#define HENKA_SCENE_DOCUMENT2D_MAX_REPEAT_SPRITES 16U
henka_result henka_scene_document2d_max_items(const henka_scene_document2d* projection,size_t* count);
/* Borrow the canonical static tile collision snapshot for explicit controller
 * or overlap calls. Cell IDs match the composed sprite snapshot. Hiding a
 * visual layer does not disable collision. Pointer valid until destruction.
 * This does not install the boxes in a physics world or schedule gameplay. */
const henka_physics2d_box* henka_scene_document2d_tile_collision(
    const henka_scene_document2d* projection,size_t* count);
/* Resolve an actual projected tile cell key to its owning persistent object
 * and coordinates. Cell presentation IDs are local to this projection. */
henka_result henka_scene_document2d_tile_cell(const henka_scene_document2d* projection,
    uint64_t cell_key,henka_scene_document_id* object,int32_t* x,int32_t* y);
/* Set only the projection's inspection camera; the authored document is unchanged.
 * The camera must satisfy the planar view contract; aspect is resized to viewport. */
henka_result henka_scene_document2d_set_view_camera(henka_scene_document2d* projection,
    const henka_camera* camera, henka_camera2d_viewport viewport);
henka_result henka_scene_document2d_resize(henka_scene_document2d* projection,
    henka_camera2d_viewport viewport);
/* Existing one-shot frame submission contract; arrays and projection must
 * remain live until completion or cancellation. Uses the owning manager's engine. */
henka_result henka_scene_document2d_submit(henka_engine* engine,
    const henka_scene_document2d* projection, henka_sprite2d_item* items,
    henka_sprite2d_draw* draws, henka_sprite2d_batch* batches, size_t capacity, size_t* required);

/* A bounded Play session using an independent canonical scene projection.
 * Exactly one authored root-leaf player sprite is required. No mutable
 * scene is exposed; controller/animation/camera state is owned by the
 * session. The project root and asset manager follow the projection contract.
 * Destroy only after queued frame completion/cancellation. */
#define HENKA_PLAY2D_HZ HENKA_PARTICLE2D_HZ
#define HENKA_PLAY2D_MOVING UINT32_C(1)
#define HENKA_PLAY2D_GROUNDED UINT32_C(2)
#define HENKA_PLAY2D_FACING_LEFT UINT32_C(4)
#define HENKA_PLAY2D_RISING UINT32_C(8)
#define HENKA_PLAY2D_FALLING UINT32_C(16)
#define HENKA_PLAY2D_BLOCKED UINT32_C(32)
typedef struct henka_play2d henka_play2d;
typedef enum henka_play2d_trigger_kind {
    HENKA_PLAY2D_TRIGGER_BEGIN=0,HENKA_PLAY2D_TRIGGER_STAY,HENKA_PLAY2D_TRIGGER_END
} henka_play2d_trigger_kind;
typedef struct henka_play2d_trigger_event {
    uint64_t cell_id;
    henka_play2d_trigger_kind kind;
} henka_play2d_trigger_event;
/* Last successful tick's traversed-path trigger observations, in stable
 * cell-ID order. A crossing is BEGIN then END on the first subsequent tick
 * without observation; a persistent observation is STAY. Tick zero is empty.
 * Borrowed until the next successful tick or destruction. */
const henka_play2d_trigger_event* henka_play2d_trigger_events(const henka_play2d* play,size_t* count);
typedef struct henka_play2d_status {
    uint64_t tick;
    henka_scene_document_id player;
    henka_controller2d_state controller;
    henka_physics2d_motion motion;
    uint32_t animation_flags;
    henka_animation2d_state animation;
    henka_animation2d_step_result animation_step;
    uint64_t animation_event_count; /* 0 or 1 at the fixed single-tick step. */
    henka_sprite2d_event animation_event;
} henka_play2d_status;
henka_result henka_play2d_create(const henka_scene_document* document,
    henka_asset_manager* assets,const char* project_root,henka_camera2d_viewport viewport,
    henka_play2d** out);
/* Explicit authored-script opt-in. Compiles confined persisted attachments on
 * supported non-player objects without invoking lifecycle handlers. The
 * dedicated host is borrowed and must outlive play; do not share its event
 * queue with another runtime. Configure gameplay bindings, then call start
 * exactly once. A failed startup cannot roll back external host effects.
 * Standard projection/Play creation remains strict and rejects attachments.
 */
henka_result henka_play2d_create_with_behaviors(const henka_scene_document* document,
    henka_asset_manager* assets,const char* project_root,henka_camera2d_viewport viewport,
    henka_script_host* dedicated_host,uint32_t instruction_budget,henka_play2d** out);
henka_result henka_play2d_start_behaviors(henka_play2d* play);
void henka_play2d_destroy(henka_play2d* play);
const henka_scene_document2d* henka_play2d_projection(const henka_play2d* play);
henka_result henka_play2d_get_status(const henka_play2d* play,henka_play2d_status* out);
henka_result henka_play2d_resize(henka_play2d* play,henka_camera2d_viewport viewport);
/* Advance exactly one 1/60-second tick. Controller collision, graph
 * transition and optional follow camera preflight before one scene commit.
 * The controller flags are derived from the candidate movement; authored
 * graph regions use the source sprite's uniform grid. Runtime status and
 * scene remain unchanged on failure. A one-tick interval has at most one
 * clip boundary event; transition entry remains in animation_step.
 * Optional gameplay dispatch runs only after successful simulation publication. */
henka_result henka_play2d_step(henka_play2d* play,henka_controller2d_input input);
/* Optional sparse per-actor condition updates at the same tick boundary.
 * Duplicate/unknown object IDs reject the whole tick. Flags persist in
 * runtime until changed and are never saved to the authoring document. */
typedef struct henka_play2d_animation_input {
    henka_scene_document_id object;
    uint32_t flags;
} henka_play2d_animation_input;
henka_result henka_play2d_step_with_animation_inputs(henka_play2d* play,henka_controller2d_input input,
    const henka_play2d_animation_input* animation_inputs,size_t count);

/* Opt-in runtime rigid-body configuration before the first Play tick. Body
 * IDs identify persistent root-leaf document objects; canonical scene poses
 * replace supplied initial XY/rotation. Unit scale is required. Existing
 * static tile boxes are added as immovable convex bodies when masks match;
 * matching one-way boxes are imported as directional static surfaces.
 * Tile triggers participate in world contacts. The world capacity includes
 * these tile bodies. Empty initial worlds are valid. Controllers remain
 * separate unless coupled physics is explicitly enabled before tick one.
 * No HSCN schema change; caller supplies configuration on each restart.
 * The session copies the configuration and owns all simulation buffers. */
henka_result henka_play2d_bind_world(henka_play2d* play,
    const henka_world2d* initial,const henka_world2d_config* config);
/* Headless authored-physics preflight, shared by Play and authoring tools.
 * Reads the confined initial H2PW asset, if present; resolves stable body
 * IDs, substitutes canonical document poses, validates controller roles,
 * coupling, tick configuration and initial-state invariants. A document
 * without a physics asset returns has_world=false and empty outputs.
 * Output values remain unchanged on failure. Tile/atlas availability and
 * geometry-dependent Play acceptance still require the real projection. */
henka_result henka_scene_document2d_prepare_initial_physics(const henka_scene_document* document,
    const char* root,henka_world2d* initial,henka_world2d_config* config,bool* has_world);
/* Read-only committed snapshot, valid until the next successful tick or
 * destruction. NULL means no bound world. Do not retain across a tick. */
const henka_world2d* henka_play2d_world(const henka_play2d* play);
/* Explicit load commands target bound bodies; force accumulates until a
 * successful fixed tick, and impulses modify the committed velocity. */
henka_result henka_play2d_world_force(henka_play2d* play,uint64_t id,henka_vec2 force,henka_vec2 offset);
henka_result henka_play2d_world_impulse(henka_play2d* play,uint64_t id,henka_vec2 impulse,henka_vec2 offset);
henka_result henka_play2d_world_set_kinematic_velocity(henka_play2d* play,uint64_t id,
    henka_vec2 velocity,float angular_velocity);

/* Independent runtime controllers share the existing static tile collision
 * snapshot and Play tick. A root-leaf sprite may have either a controller
 * or a convex body, never both. These bindings are runtime-only. */
#define HENKA_PLAY2D_MAX_CONTROLLERS 16U
/* Enable one collision proxy per existing controller (player included)
 * after binding the world and all controllers, before the first tick.
 * Each proxy uses the controller's collision half extents/mask and the
 * supplied reciprocal layer/friction. IDs remain the document object IDs.
 * Proxies are prescribed kinematics, not a second transform writer.
 * Controller paths are constrained against static convex bodies and other
 * controllers; dynamic bodies receive actual CCD impulses from proxies.
 * Platformer controllers inherit translation from a selected nonrotating
 * kinematic support; conflicting trajectories fail atomically.
 * If a push cannot converge, one conservative retry treats dynamics as
 * blockers. An unresolved tick fails atomically. Coupling is runtime-only;
 * additional controllers cannot be bound after successful enablement. */
typedef struct henka_play2d_collision_binding {
    henka_scene_document_id object;
    uint32_t layer;
    float friction;
} henka_play2d_collision_binding;
henka_result henka_play2d_enable_coupled_physics(henka_play2d* play,
    const henka_play2d_collision_binding* bindings,size_t count);
#define HENKA_PLAY2D_NAV_MAX_CELLS 1024U
typedef enum henka_play2d_nav_state {
    HENKA_PLAY2D_NAV_IDLE=0,HENKA_PLAY2D_NAV_FOLLOWING,HENKA_PLAY2D_NAV_ARRIVED,
    HENKA_PLAY2D_NAV_BLOCKED,HENKA_PLAY2D_NAV_UNREACHABLE
} henka_play2d_nav_state;
typedef struct henka_play2d_nav_grid {
    henka_vec2 origin; /* World center of cell (0,0). */
    float cell_size;
    uint32_t width,height;
} henka_play2d_nav_grid;
typedef struct henka_play2d_nav_status {
    henka_play2d_nav_state state;
    size_t waypoint,count;
    henka_vec2 goal;
} henka_play2d_nav_status;
typedef struct henka_play2d_controller_status {
    henka_scene_document_id object;
    henka_controller2d_state controller;
    henka_physics2d_motion motion;
    uint32_t animation_flags;
    henka_play2d_nav_status navigation;
} henka_play2d_controller_status;
typedef struct henka_play2d_controller_input {
    henka_scene_document_id object;
    henka_controller2d_input input;
} henka_play2d_controller_input;
henka_result henka_play2d_bind_controller(henka_play2d* play,henka_scene_document_id object,
    const henka_controller2d_config* config);
henka_result henka_play2d_get_controller(const henka_play2d* play,henka_scene_document_id object,
    henka_play2d_controller_status* out);
/* Last successful tick's independent-controller tile overlap transitions.
 * The lifetime/order/swept-observation semantics match the player API.
 * Unknown IDs and empty history yield NULL with count zero. */
const henka_play2d_trigger_event* henka_play2d_controller_trigger_events(
    const henka_play2d* play,henka_scene_document_id object,size_t* count);
/* Plan a deterministic four-neighbor route using the actor's full swept
 * box against canonical static tile geometry. One-way tiles are treated
 * conservatively as solid when planning. Only top-down controllers with
 * positive speed are supported. Origin is a cell center, and the nearest
 * cell to the actor must be reachable. No path is a successful UNREACHABLE
 * status; invalid requests preserve the prior route. Routes are runtime
 * only. While a route owns motion (including terminal states), explicit
 * manual inputs are rejected until cancellation. Replanning is explicit.
 * The follower moves at configured speed, stopping at every waypoint. */
henka_result henka_play2d_navigate(henka_play2d* play,henka_scene_document_id object,
    const henka_play2d_nav_grid* grid,uint32_t goal_x,uint32_t goal_y);
henka_result henka_play2d_cancel_navigation(henka_play2d* play,henka_scene_document_id object);
/* Sparse controller inputs: omitted controllers receive neutral input.
 * Duplicates/unknown IDs reject the entire tick. Movement owns the six
 * HENKA_PLAY2D_* graph flag bits for bound animated sprites; other bits
 * remain caller-controlled. The primary player remains a separate input.
 * All controller, world, animation, particle and camera states commit
 * together. The opt-in coupled mode also sweeps against static convex
 * bodies and other controllers and drives dynamic-body contacts. */
henka_result henka_play2d_step_with_inputs(henka_play2d* play,henka_controller2d_input input,
    const henka_play2d_controller_input* controllers,size_t controller_count,
    const henka_play2d_animation_input* animations,size_t animation_count);

/* The dedicated runtime and its already-bound script backends are caller-owned.
 * Attach before the first tick; the caller starts/stops lifecycle instances
 * and supplies host dispatch. Play dispatches fixed update, player and
 * independent controller tile triggers, then convex collision/trigger
 * signals in solver order. Tile contacts identify persistent layer objects.
 * The entire tick is refused before commit when the signal budget would
 * be exceeded; events are never silently discarded.
 * Callbacks may not reenter, mutate or destroy the Play session. Dispatch
 * errors are reported separately; a committed physics tick is never retried. */
#define HENKA_PLAY2D_MAX_BEHAVIOR_SIGNALS 4096U
henka_result henka_play2d_bind_behaviors(henka_play2d* play,henka_script_behavior_runtime* runtime);

#define HENKA_PLAY2D_MAX_AUDIO_CUES 16U
typedef enum henka_play2d_audio_event {
    HENKA_PLAY2D_AUDIO_PLAYER_TRIGGER=0,HENKA_PLAY2D_AUDIO_GRAPH_ENTRY,
    HENKA_PLAY2D_AUDIO_NAV_ARRIVAL,HENKA_PLAY2D_AUDIO_CONTROLLER_TRIGGER,
    HENKA_PLAY2D_AUDIO_BODY_CONTACT,HENKA_PLAY2D_AUDIO_BODY_TRIGGER
} henka_play2d_audio_event;
typedef struct henka_play2d_audio_cue {
    henka_scene_document_id source;
    henka_scene_document_id emitter;
    henka_play2d_audio_event event;
    /* 0 matches any. Tile cues match cell ID, graph cues state ID,
     * body cues the other persistent object/layer ID; arrival requires 0. */
    uint64_t event_id;
    const henka_audio_clip* clip;
    henka_audio_voice_desc voice; /* Non-looping only. */
} henka_play2d_audio_cue;
typedef struct henka_play2d_gameplay_report {
    uint64_t tick;
    size_t behavior_attempted,behavior_failed,audio_attempted,audio_failed;
    henka_result first_error;
} henka_play2d_gameplay_report;
/* Cues use the production mixer with a generation-checked scene entity.
 * The system and resident clips must outlive Play. One voice per cue;
 * repeated events restart that voice. Bind before tick one. The caller
 * serializes stepping, callbacks and audio mixing. All events are consumed
 * once after the simulation commit, even when dispatch reports failure. */
henka_result henka_play2d_bind_audio_cues(henka_play2d* play,henka_audio_system* audio,
    const henka_play2d_audio_cue* cues,size_t count);
henka_result henka_play2d_get_gameplay_report(const henka_play2d* play,
    henka_play2d_gameplay_report* out);

/* Queue a presentation-only shake/zoom effect for the next successful
 * tick. Replacement/cancellation do not change the current camera until
 * the next successful tick; resize re-samples the committed effect age.
 * Pixel-aligned profiles refuse continuous zoom pulses. */
henka_result henka_play2d_camera_effect(henka_play2d* play,const henka_camera2d_effect* effect);
henka_result henka_play2d_cancel_camera_effect(henka_play2d* play);

/* Runtime attachment of an authored emitter, visible point light or
 * visible rectangular shadow blocker to an ordinary root sprite.
 * Translation only: offset is in world XY, not rotated by the target.
 * Particle sampling is attached-space translation (existing live particles
 * travel with the emitter); world-space birth history is not implied.
 * Bind once per object before tick one. Changes start on the first
 * successful tick; the authoring document is never modified.
 * Complete/cancel any queued sprite frame before stepping Play, as lighting
 * is borrowed by the renderer until completion. */
#define HENKA_PLAY2D_MAX_ATTACHMENTS (HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS+HENKA_LIGHT2D_MAX_POINTS+HENKA_LIGHT2D_MAX_OCCLUDERS)
henka_result henka_play2d_attach_presentation(henka_play2d* play,henka_scene_document_id object,
    henka_scene_document_id target,henka_vec2 offset);

/* Configure a visible authored point's sampled shadow radius before
 * tick one. Radius zero restores hard shadows. The value must not
 * exceed the light radius. Runtime-only, no authored scene mutation. */
henka_result henka_play2d_light_softness(henka_play2d* play,henka_scene_document_id light,float radius);

/* Use world-space birth origins instead of attached-space translation for
 * a presentation-attached emitter. Opt in before tick one. The session
 * allocates only its maximum live birth groups; failed ticks never publish
 * a birth. Restarting a finite effect replaces its previous instances. */
henka_result henka_play2d_particle_world_space(henka_play2d* play,henka_scene_document_id emitter);

#endif

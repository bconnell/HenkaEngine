#ifndef HENKA_SCENE2D_RUNTIME_H
#define HENKA_SCENE2D_RUNTIME_H

#include <stddef.h>
#include <henka/camera.h>
#include <henka/scene2d.h>
#include <henka/scene.h>

/* The existing henka_camera is the sole camera authority. Screen coordinates
 * are framebuffer pixels from the top left, with integer pixel edges. */
typedef struct henka_camera2d_viewport { int width, height; } henka_camera2d_viewport;
typedef struct henka_camera2d_bounds { henka_vec2 minimum, maximum; } henka_camera2d_bounds;
typedef struct henka_camera2d_follow {
    henka_vec2 dead_zone; /* Full width/height in world units. */
    float look_ahead_seconds, responsiveness;
} henka_camera2d_follow;

henka_result henka_camera2d_configure(henka_camera* camera, henka_camera2d_viewport viewport,
    henka_vec2 center, float height);
henka_result henka_camera2d_resize(henka_camera* camera, henka_camera2d_viewport viewport);
henka_result henka_camera2d_world_to_screen(const henka_camera* camera,
    henka_camera2d_viewport viewport, henka_vec2 world, henka_vec2* out_screen);
henka_result henka_camera2d_screen_to_world(const henka_camera* camera,
    henka_camera2d_viewport viewport, henka_vec2 screen, henka_vec2* out_world);
henka_result henka_camera2d_pan(henka_camera* camera, henka_camera2d_viewport viewport,
    henka_vec2 screen_delta);
henka_result henka_camera2d_zoom_at(henka_camera* camera, henka_camera2d_viewport viewport,
    henka_vec2 anchor, float factor, float minimum_height, float maximum_height);
henka_result henka_camera2d_pixel_align(henka_camera* camera, henka_camera2d_viewport viewport,
    float pixels_per_unit, unsigned int integer_zoom);
henka_result henka_camera2d_clamp(henka_camera* camera, henka_camera2d_viewport viewport,
    henka_camera2d_bounds bounds);
henka_result henka_camera2d_follow_target(henka_camera* camera, henka_camera2d_viewport viewport,
    henka_vec2 target, henka_vec2 velocity, henka_camera2d_follow follow, float delta_seconds,
    const henka_camera2d_bounds* bounds);
/* Optional authored follow and presentation policy. Disabled fields are
 * ignored. Pixel alignment affects only the presentation camera, not the
 * continuous follow accumulator. When bounds and alignment are both used,
 * reject a viewport if no legal snapped center exists. */
typedef struct henka_camera2d_profile {
    henka_camera2d_follow follow;
    bool bounded, pixel_aligned;
    henka_camera2d_bounds bounds;
    float pixels_per_unit;
    uint32_t integer_zoom;
} henka_camera2d_profile;
henka_result henka_camera2d_validate_profile(const henka_camera2d_profile* profile);
/* The continuous input is a candidate value; outputs must be distinct.
 * Resize, optionally follow, clamp and derive a pixel-aligned presentation.
 * On failure neither output changes. A fixed camera does not use target. */
henka_result henka_camera2d_apply_profile(const henka_camera* previous,henka_camera2d_viewport viewport,
    const henka_camera2d_profile* profile,bool follow,henka_vec2 target,henka_vec2 velocity,float dt,
    henka_camera* continuous,henka_camera* presentation);
henka_result henka_camera2d_parallax(henka_vec2 camera_delta, henka_vec2 factor, henka_vec2* out_offset);

/* Presentation-only fixed-tick damped shake and zoom pulse. Amplitudes
 * are framebuffer pixels. Zoom delta is relative to the base height;
 * pixel-aligned profiles reject nonzero zoom pulses. No hidden clock,
 * RNG state, accumulated drift or mutation of the continuous camera. */
typedef struct henka_camera2d_effect {
    uint64_t seed;
    uint32_t duration_ticks,period_ticks;
    henka_vec2 shake_pixels;
    float zoom_delta;
} henka_camera2d_effect;
henka_result henka_camera2d_effect_validate(const henka_camera2d_effect* effect);
henka_result henka_camera2d_effect_sample(const henka_camera* base,henka_camera2d_viewport viewport,
    const henka_camera2d_profile* profile,const henka_camera2d_effect* effect,
    uint64_t elapsed_ticks,henka_camera* presentation);

/* Caller owns immutable frame table; ticks are caller-selected units. Ping
 * pong traverses endpoints once per period. No allocations or hidden timer. */
#define HENKA_SPRITE2D_MAX_FRAMES 4096U
typedef enum henka_sprite2d_playback {
    HENKA_SPRITE2D_ONCE = 0, HENKA_SPRITE2D_LOOP, HENKA_SPRITE2D_PING_PONG
} henka_sprite2d_playback;
typedef struct henka_sprite2d_frame { uint64_t region_id; uint32_t duration_ticks; } henka_sprite2d_frame;
typedef struct henka_sprite2d_sample {
    uint64_t region_id;
    size_t frame_index;
    uint32_t elapsed_ticks;
    bool finished, reverse;
} henka_sprite2d_sample;
henka_result henka_sprite2d_sample_clip(const henka_sprite2d_frame* frames, size_t count,
    henka_sprite2d_playback playback, uint64_t ticks, henka_sprite2d_sample* out_sample);


/* Ordered clip boundary events in (previous_tick, current_tick].
 * Entry events identify the newly entered frame, including loop wraps;
 * a one-shot emits a single completion at its duration, retaining its
 * final frame. Tick zero is not emitted: sample it when starting a clip.
 * NULL/0 counts exactly even for very large intervals. Output is bounded
 * and transactional; on LIMIT, required_count is still returned.
 * Frame input and both output buffers must be disjoint; keep frame input
 * immutable for the duration of the call. */
#define HENKA_SPRITE2D_MAX_EVENTS 65536U
typedef struct henka_sprite2d_event {
    uint64_t tick, region_id;
    size_t frame_index;
    bool reverse, finished;
} henka_sprite2d_event;
henka_result henka_sprite2d_clip_events(const henka_sprite2d_frame* frames, size_t count,
    henka_sprite2d_playback playback, uint64_t previous_tick, uint64_t current_tick,
    henka_sprite2d_event* events, size_t capacity, uint64_t* required_count);


/* Immutable caller-owned animation graph. State IDs are nonzero and
 * sorted; transitions refer to exact IDs. Conditions are level-triggered
 * bit masks supplied by gameplay. Higher priority wins, ties use authored
 * order. At most one transition is evaluated at the beginning of each
 * explicit fixed tick; no implicit chains or hidden clocks. */
#define HENKA_ANIMATION2D_MAX_STATES 256U
#define HENKA_ANIMATION2D_MAX_TRANSITIONS 4096U
#define HENKA_ANIMATION2D_MAX_TOTAL_FRAMES 16384U
typedef struct henka_animation2d_state_def {
    uint64_t id;
    const henka_sprite2d_frame* frames;
    size_t frame_count;
    henka_sprite2d_playback playback;
} henka_animation2d_state_def;
typedef struct henka_animation2d_transition {
    uint64_t from_id, to_id, minimum_ticks;
    uint32_t required_flags, forbidden_flags;
    int32_t priority;
    bool require_finished;
} henka_animation2d_transition;
typedef struct henka_animation2d_graph {
    const henka_animation2d_state_def* states;
    size_t state_count;
    const henka_animation2d_transition* transitions;
    size_t transition_count;
} henka_animation2d_graph;
typedef struct henka_animation2d_state {
    uint64_t state_id, elapsed_ticks;
} henka_animation2d_state;
typedef struct henka_animation2d_step_result {
    uint64_t previous_id, current_id;
    bool transitioned;
    henka_sprite2d_sample entry, sample;
} henka_animation2d_step_result;
/* Validate the whole graph, then start the requested state at tick zero.
 * No output mutation on failure. */
henka_result henka_animation2d_start(const henka_animation2d_graph* graph, uint64_t state_id,
    henka_animation2d_state* out_state, henka_sprite2d_sample* out_sample);
/* Evaluate conditions at the start of a nonzero fixed tick and advance
 * only the selected clip by delta_ticks. Events are local to that clip;
 * a transition's tick-zero entry is reported separately. Completion can
 * trigger a transition on the following tick. On LIMIT, only required_count
 * changes. NULL/0 previews count and candidate state, without event writes.
 * Graph, input and output storage must be stable and disjoint. */
henka_result henka_animation2d_step(const henka_animation2d_graph* graph,
    const henka_animation2d_state* state, uint32_t flags, uint64_t delta_ticks,
    henka_sprite2d_event* events, size_t capacity, uint64_t* required_count,
    henka_animation2d_state* out_state, henka_animation2d_step_result* out_result);


/* Sorted caller-owned region identities map animation frames to actual atlas
 * geometry and texture keys. Resource lifetime remains with the caller.
 * Applying a sample changes only the existing sprite's region and texture;
 * tint, material, order and canonical transform are preserved. Missing or
 * invalid bindings leave the scene and its revisions unchanged. */
#define HENKA_ANIMATION2D_MAX_REGIONS 16384U
typedef struct henka_animation2d_region_binding {
    uint64_t region_id, texture_key;
    henka_sprite2d_region region;
} henka_animation2d_region_binding;
henka_result henka_scene_apply_sprite2d_sample(henka_scene* scene, henka_entity entity,
    const henka_sprite2d_sample* sample, const henka_animation2d_region_binding* bindings,
    size_t binding_count);

/* Start validates every graph frame against the sorted atlas registry,
 * then applies the first sample via the canonical scene setter. Graph and
 * bindings remain immutable and caller-owned until playback ends.
 * Outputs must be disjoint from each other and from graph/registry storage. */
henka_result henka_scene_start_sprite2d_animation(henka_scene* scene,henka_entity entity,
    const henka_animation2d_graph* graph,uint64_t state_id,
    const henka_animation2d_region_binding* bindings,size_t count,
    henka_animation2d_state* out_state,henka_sprite2d_sample* out_sample);
/* Explicit timeline seek into the chosen state, with no transition or
 * boundary event emission. Full graph/registry preflight and canonical
 * scene update precede cursor publication; all uint64_t ticks are valid.
 * A later step still enforces arithmetic overflow checks. */
henka_result henka_scene_seek_sprite2d_animation(henka_scene* scene,henka_entity entity,
    const henka_animation2d_graph* graph,uint64_t state_id,uint64_t ticks,
    const henka_animation2d_region_binding* bindings,size_t count,
    henka_animation2d_state* out_state,henka_sprite2d_sample* out_sample);
/* Advance a successfully started graph on an explicit fixed tick.
 * State/result/count publish only on scene update success (LIMIT from
 * event capacity returns required_count alone). Scratch may change on
 * later scene failure; consume events only on SUCCESS. NULL/0 suppresses
 * event writes but still advances the scene and reports the count.
 * All caller storage must be valid and disjoint from scene ownership. */
henka_result henka_scene_step_sprite2d_animation(henka_scene* scene,henka_entity entity,
    const henka_animation2d_graph* graph,henka_animation2d_state* state,uint32_t flags,uint64_t delta_ticks,
    const henka_animation2d_region_binding* bindings,size_t count,
    henka_sprite2d_event* scratch,size_t capacity,uint64_t* required_count,henka_animation2d_step_result* out_result);

/* A per-frame snapshot of canonical entity transform and resolved atlas
 * state. Keys are caller-resolved resource identities, not owned handles. */
#define HENKA_SPRITE2D_MAX_DRAWS 65536U
/* Built-in sprite blend materials; custom shaders are not implied. */
#define HENKA_SPRITE2D_MATERIAL_ALPHA UINT64_C(0)
#define HENKA_SPRITE2D_MATERIAL_ADDITIVE UINT64_C(1)
typedef struct henka_sprite2d_item {
    henka_transform world;
    henka_sprite2d_region region;
    henka_vec4 tint;
    uint64_t entity_id, texture_key, material_key;
    int32_t layer, order;
    bool visible;
} henka_sprite2d_item;
/* Extract the current canonical scene sprites in storage-slot order.
 * NULL/0 measures required capacity. Validate every component's current
 * world transform and geometry before any item writes. Visibility is the
 * conjunction of scene visibility and renderer enablement. */
henka_result henka_scene_collect_sprite2d(const henka_scene* scene,
    henka_sprite2d_item* items, size_t capacity, size_t* out_count);
henka_result henka_sprite2d_validate_item(const henka_sprite2d_item* item);
/* Visible viewport-intersecting copies of an axis-aligned sprite on its
 * original world-size lattice. The original (0,0) is never duplicated;
 * all copies retain the source entity/texture identity and atlas region.
 * No allocation. NULL/0 measures; LIMIT returns required count when known
 * without modifying output. Source and output storage must be disjoint.
 * At most 256 additional copies; invisible sources need no copies. */
#define HENKA_SPRITE2D_MAX_REPEAT_COPIES 256U
henka_result henka_sprite2d_repeat(const henka_camera* camera,const henka_sprite2d_item* source,
    bool repeat_x,bool repeat_y,henka_sprite2d_item* copies,size_t capacity,size_t* required);

/* Deterministic fixed-tick sprite particles, independent of wall-clock time.
 * Births occur at delay+1, then every interval ticks. duration=0 loops;
 * otherwise only births within that many ticks are allowed. Lifetime is
 * exclusive at the death tick. Each burst has burst_count independent
 * samples. Velocity is in world units/sec, acceleration in units/sec^2.
 * Stationary source only; no collision, mutable RNG, or new entity IDs. */
#define HENKA_PARTICLE2D_HZ 60U
#define HENKA_PARTICLE2D_MAX_LIVE 128U
typedef struct henka_particle2d_config {
    uint64_t seed;
    uint32_t delay_ticks,interval_ticks,burst_count,lifetime_ticks,duration_ticks;
    henka_vec2 velocity_min,velocity_max,acceleration;
    float start_scale,end_scale,end_alpha,spin_min,spin_max;
    bool additive;
} henka_particle2d_config;
henka_result henka_particle2d_validate(const henka_particle2d_config* config,size_t* max_live);
/* Conservative full-lifetime geometry preflight for a stationary source.
 * Rejects effects that can exceed canonical transform/vertex bounds even
 * when their first frame would fit. No output mutation on failure. */
henka_result henka_particle2d_validate_source(const henka_particle2d_config* config,
    const henka_sprite2d_item* source,size_t* max_live);
/* NULL/0 measures exact count, also validates geometry. LIMIT reports
 * required count only. Source and output arrays must be disjoint.
 * Oldest birth first, then burst index; all retain source identity. */
henka_result henka_particle2d_sample(const henka_particle2d_config* config,
    const henka_sprite2d_item* source,uint64_t tick,henka_sprite2d_item* items,size_t capacity,size_t* required);

/* Optional world-space birth positions. A caller-owned bounded ring
 * stores one position per live birth group (group = elapsed/interval).
 * A ring slot is valid only when its group matches exactly. Capacity must
 * cover the maximum simultaneous groups; arrays are disjoint. Missing
 * active origins reject sampling without publishing output. */
typedef struct henka_particle2d_birth_origin {
    uint64_t group;
    henka_vec2 position;
    bool valid;
} henka_particle2d_birth_origin;
henka_result henka_particle2d_sample_history(const henka_particle2d_config* config,
    const henka_sprite2d_item* source,uint64_t tick,
    const henka_particle2d_birth_origin* history,size_t history_capacity,
    henka_sprite2d_item* items,size_t capacity,size_t* required);

/* Bounded linear-light XY illumination. Layer ranges select receivers;
 * shadow masks select opaque world-space rectangle blockers independently
 * of render order. NULL lighting is the existing unlit presentation.
 * No normal maps, translucent occlusion or HDR postprocessing implied. */
#define HENKA_LIGHT2D_MAX_POINTS 8U
#define HENKA_LIGHT2D_MAX_OCCLUDERS 16U
typedef struct henka_light2d_point {
    henka_vec2 position;
    float radius,intensity;
    henka_vec3 color;
    int32_t minimum_layer,maximum_layer;
    uint32_t shadow_mask;
} henka_light2d_point;
typedef struct henka_light2d_occluder {
    henka_vec2 minimum,maximum;
    uint32_t mask;
} henka_light2d_occluder;
typedef struct henka_light2d_frame {
    henka_vec3 ambient;
    int32_t minimum_layer,maximum_layer;
    size_t point_count,occluder_count;
    henka_light2d_point points[HENKA_LIGHT2D_MAX_POINTS];
    henka_light2d_occluder occluders[HENKA_LIGHT2D_MAX_OCCLUDERS];
    /* Zero preserves hard shadows. Positive radii use five equally
     * weighted source samples on the receiver-perpendicular diameter. */
    float soft_radius[HENKA_LIGHT2D_MAX_POINTS];
} henka_light2d_frame;
henka_result henka_light2d_validate(const henka_light2d_frame* frame);
/* CPU reference for the fragment lighting contract: quadratic radial
 * falloff, additive linear RGB multiplier and sampled segment/AABB shadows.
 * A point outside the ambient receiver range is unlit (multiplier one).
 * Output is unchanged on invalid inputs. */
henka_result henka_light2d_evaluate(const henka_light2d_frame* frame,henka_vec2 point,
    int32_t layer,henka_vec3* multiplier);

typedef struct henka_sprite2d_vertex { henka_vec3 position; henka_vec2 uv; henka_vec4 tint; } henka_sprite2d_vertex;
typedef struct henka_sprite2d_draw {
    henka_sprite2d_vertex vertices[4];
    size_t source_index;
    uint64_t entity_id, texture_key, material_key;
    int32_t layer, order;
    float depth;
} henka_sprite2d_draw;
typedef struct henka_sprite2d_batch { size_t first, count; uint64_t texture_key, material_key; } henka_sprite2d_batch;
/* Caller-owned non-overlapping arrays with capacity >= input count. Validate
 * all items before writing. Cull by rotated AABB and camera depth, sort by
 * layer/order/depth/entity/submission, merge only adjacent compatible draws.
 * Produces CPU render data, not a GPU submission or persisted component. */
henka_result henka_sprite2d_prepare(const henka_camera* camera, henka_camera2d_viewport viewport,
    const henka_sprite2d_item* items, size_t count, henka_sprite2d_draw* draws,
    henka_sprite2d_batch* batches, size_t capacity, size_t* out_draw_count, size_t* out_batch_count);

/* Geometric picking against the ordered output of sprite2d_prepare, using
 * the same camera and viewport. Screen coordinates are viewport-local
 * framebuffer pixels from the top left. Returns the last covering draw
 * index (painter order), or SIZE_MAX on a miss, including outside the
 * half-open viewport. Quad edges are inclusive; degenerate triangles
 * have no area. This does not sample texture alpha or resolve an entity
 * handle. Caller retains stable, disjoint input/output storage. On invalid
 * input, the output remains unchanged. No allocations or sorting. */
henka_result henka_sprite2d_pick(const henka_camera* camera,henka_camera2d_viewport viewport,
    henka_vec2 screen,const henka_sprite2d_draw* draws,size_t count,size_t* out_draw_index);

/* Resolve geometric selection directly against the scene's current canonical
 * sprite snapshot and camera. Scratch arrays must have capacity for every
 * scene sprite, including invisible ones; NULL arrays are allowed at zero
 * capacity. On success returns the generation-checked entity or
 * HENKA_INVALID_ENTITY, plus the total sprite count. On capacity LIMIT only
 * required_count changes when known; over the absolute scene limit it is
 * unchanged. Other errors preserve both outputs. Scratch may change on a
 * later error. Caller must keep storage disjoint and the scene stable during
 * the synchronous operation. No GPU texture/alpha validation or mutation. */
henka_result henka_scene_pick_sprite2d(const henka_scene* scene,henka_camera2d_viewport viewport,
    henka_vec2 screen,henka_sprite2d_item* items,henka_sprite2d_draw* draws,
    henka_sprite2d_batch* batches,size_t capacity,size_t* required_count,henka_entity* out_entity);

#endif

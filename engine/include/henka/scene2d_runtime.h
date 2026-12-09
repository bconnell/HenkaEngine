#ifndef HENKA_SCENE2D_RUNTIME_H
#define HENKA_SCENE2D_RUNTIME_H

#include <stddef.h>
#include <henka/camera.h>
#include <henka/scene2d.h>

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
henka_result henka_camera2d_parallax(henka_vec2 camera_delta, henka_vec2 factor, henka_vec2* out_offset);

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

/* A per-frame snapshot of canonical entity transform and resolved atlas
 * state. Keys are caller-resolved resource identities, not owned handles. */
#define HENKA_SPRITE2D_MAX_DRAWS 65536U
typedef struct henka_sprite2d_item {
    henka_transform world;
    henka_sprite2d_region region;
    henka_vec4 tint;
    uint64_t entity_id, texture_key, material_key;
    int32_t layer, order;
    bool visible;
} henka_sprite2d_item;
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

#endif

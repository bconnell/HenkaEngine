#ifndef HENKA_PHYSICS2D_TOOLS_H
#define HENKA_PHYSICS2D_TOOLS_H

#include <henka/physics2d_world.h>
#include <henka/scene2d_runtime.h>

/* Transactional authoring edits, sorted by domain (body before joint) and
 * ID. At most one edit per domain/ID. Deletions are applied before upserts,
 * so full-capacity replacement works. Joint dependencies are validated
 * against the final candidate; no implicit cascades. Runtime history/tick
 * are preserved and any warm cache is invalidated on successful edits.
 * Detach exclusive scene links before changing body identities/bindings. */
#define HENKA_WORLD2D_MAX_EDITS (2U*(HENKA_WORLD2D_MAX_BODIES+HENKA_WORLD2D_MAX_JOINTS))
typedef enum henka_world2d_edit_kind {
    HENKA_WORLD2D_BODY_UPSERT=0,HENKA_WORLD2D_BODY_ERASE,
    HENKA_WORLD2D_JOINT_UPSERT,HENKA_WORLD2D_JOINT_ERASE
} henka_world2d_edit_kind;
typedef struct henka_world2d_edit {
    henka_world2d_edit_kind kind;
    uint64_t id;
    union {
        henka_world2d_body body;
        henka_world2d_joint joint;
    } value;
} henka_world2d_edit;
henka_result henka_world2d_apply_edits(henka_world2d* world,henka_world2d* scratch,
    const henka_world2d_config* config,const henka_world2d_edit* edits,size_t count);

/* Exact pose-space point containment (including edges), stable body ID
 * order, layer mask and optional triggers. NULL/0 measures capacity;
 * LIMIT changes only required_count. No scene mutation. */
henka_result henka_world2d_pick(const henka_world2d* world,henka_vec2 point,
    uint32_t mask,bool include_triggers,uint64_t* ids,size_t capacity,size_t* required_count);

typedef struct henka_world2d_ray_hit {
    uint64_t id;
    double fraction;
    henka_vec2 point,normal;
    bool initial_overlap,trigger;
} henka_world2d_ray_hit;
/* Finite segment origin + displacement*fraction, 0 <= fraction <= 1.
 * Results sorted by fraction then stable ID. Initial overlap gives zero
 * fraction and zero normal. No dependence on body velocity. */
henka_result henka_world2d_raycast(const henka_world2d* world,henka_vec2 origin,
    henka_vec2 displacement,uint32_t mask,bool include_triggers,
    henka_world2d_ray_hit* hits,size_t capacity,size_t* required_count);

#define HENKA_WORLD2D_DEBUG_SHAPES UINT32_C(1)
#define HENKA_WORLD2D_DEBUG_JOINTS UINT32_C(2)
#define HENKA_WORLD2D_DEBUG_VELOCITIES UINT32_C(4)
#define HENKA_WORLD2D_DEBUG_CONTACTS UINT32_C(8)
#define HENKA_WORLD2D_DEBUG_ALL UINT32_C(15)
#define HENKA_WORLD2D_DEBUG_MAX_LINES (64U*HENKA_WORLD2D_MAX_BODIES+HENKA_WORLD2D_MAX_JOINTS+HENKA_WORLD2D_MAX_BODIES+2U*HENKA_WORLD2D_MAX_CONTACTS)
typedef enum henka_world2d_debug_kind {
    HENKA_WORLD2D_DEBUG_STATIC=0,HENKA_WORLD2D_DEBUG_DYNAMIC,
    HENKA_WORLD2D_DEBUG_SLEEPING,HENKA_WORLD2D_DEBUG_TRIGGER,
    HENKA_WORLD2D_DEBUG_JOINT,HENKA_WORLD2D_DEBUG_VELOCITY,
    HENKA_WORLD2D_DEBUG_CONTACT,HENKA_WORLD2D_DEBUG_KINEMATIC,HENKA_WORLD2D_DEBUG_ONE_WAY
} henka_world2d_debug_kind;
typedef struct henka_world2d_debug_line {
    henka_vec2 first,second;
    uint64_t first_id,second_id;
    henka_world2d_debug_kind kind;
} henka_world2d_debug_line;
typedef struct henka_world2d_debug_config {
    uint32_t flags,circle_segments;
    float velocity_seconds,normal_length;
} henka_world2d_debug_config;
/* Collect shape outlines, joint anchor segments, velocity vectors and
 * current (not historical) solid/trigger contact normals. Caller owns
 * buffers; zero-length lines are omitted. */
henka_result henka_world2d_debug_collect(const henka_world2d* world,
    const henka_world2d_config* config,const henka_world2d_debug_config* debug,
    henka_world2d_debug_line* lines,size_t capacity,size_t* required_count);

typedef struct henka_world2d_overlay_config {
    uint64_t white_texture_key,entity_id_base;
    float thickness,depth;
    int32_t layer,order;
    bool texture_vertically_flipped;
} henka_world2d_overlay_config;
/* Convert the debug lines to ordinary unlit sprite items for the existing
 * batched renderer. Caller supplies a live 1x1 white RGBA8 texture with a
 * matching upload flip convention and a reserved nonzero entity ID range.
 * Long segments are subdivided. Count-only and no-partial-write capacity
 * semantics apply; the scene and GPU queue remain unchanged. */
henka_result henka_world2d_debug_sprites(const henka_world2d_debug_line* lines,size_t count,
    const henka_world2d_overlay_config* overlay,henka_sprite2d_item* items,
    size_t capacity,size_t* required_count);

#endif

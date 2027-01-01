#ifndef HENKA_SCENE_INTERNAL_H
#define HENKA_SCENE_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include <henka/scene.h>

/*
 * One storage contract is shared by the normal renderer build and the
 * headless runtime build.  Keeping the scene layout here prevents those
 * translation paths from silently drifting apart.
 */
/* Intrusive, slot-ordered adjacency: no separate allocations or borrowed
 * addresses into the reallocatable entity table. */
#include "local_light_collection.h"

/* Shared action preview and scene commit. Only publish the resulting
 * world transform after all hierarchy and revision checks succeed. */
henka_result henka_scene_change_entity_transform(
    henka_scene* scene,
    henka_entity entity,
    henka_transform transform,
    bool dry_run,
    henka_transform* out_world);

henka_result henka_scene_change_entity_parent(
    henka_scene* scene,
    henka_entity entity,
    henka_entity parent,
    henka_scene_parenting_mode mode,
    bool dry_run,
    henka_transform* out_world);

typedef struct henka_scene_children
{
    henka_entity first;
    henka_entity last;
    size_t count;
} henka_scene_children;

typedef struct henka_scene_entity_record
{
    bool active;
    uint64_t generation;
    bool visible;
    /* Last scene content revision changing selection eligibility. */
    uint64_t selection_revision;
    uint32_t flags;
    henka_entity selection_owner;
    henka_entity parent;
    henka_entity previous_sibling;
    henka_entity next_sibling;
    henka_scene_children children;
    char* name;
    char* tag;
    henka_transform local_transform;
    henka_transform transform;
    henka_transform previous_transform;
    bool previous_transform_valid;
    henka_mesh* mesh;
    henka_scene_lod_desc lod;
    henka_material material;
    const henka_material_asset* material_asset;
    uint64_t material_asset_revision;
    bool material_asset_overridden;
    char* material_name;
    bool has_local_bounds;
    henka_bounds local_bounds;
    henka_interaction_desc interaction;
    henka_entity interaction_proxy_parent;
    char* interaction_prompt;
    bool renderer_enabled;
    bool has_sprite2d;
    henka_scene_sprite2d sprite2d;
} henka_scene_entity_record;

typedef struct henka_scene_hierarchy_frame
{
    henka_entity entity;
    henka_transform world;
    henka_entity next_child;
    bool entered;
} henka_scene_hierarchy_frame;

/* Authoritative procedural precipitation fall speeds, world units/sec. */
#define HENKA_PRECIPITATION_RAIN_FALL_SPEED 18.0
#define HENKA_PRECIPITATION_SNOW_FALL_SPEED 2.0

typedef struct henka_precipitation_carry
{
    double rain[3], snow[3], storm;
} henka_precipitation_carry;

struct henka_scene
{
    henka_scene_entity_record* entities;
    /* Sorted live slot indices; stable handles still use the entity records. */
    uint32_t* active_slots;
    size_t entity_capacity;
    size_t entity_count;
    henka_scene_children roots;
    henka_scene_hierarchy_frame* hierarchy_frames;
    size_t hierarchy_frame_capacity;
    bool destroyed;
    size_t linked_physics_ref_count;
    const void* linked_physics2d_owner;
    size_t linked_audio_ref_count;
    henka_camera camera;
    bool has_camera;
    henka_vec3 light_direction;
    henka_vec3 light_color;
    float light_intensity;
    henka_vec3 ambient_color;
    henka_scene_environment_desc environment;
    henka_scene_precipitation_desc precipitation;
    henka_scene_reflection_probe_desc reflection_probes[HENKA_SCENE_MAX_REFLECTION_PROBES];
    bool reflection_probe_active[HENKA_SCENE_MAX_REFLECTION_PROBES];
    uint64_t render_revision;
    uint64_t content_revision;
    henka_scene_light_desc local_lights[HENKA_SCENE_MAX_LOCAL_LIGHTS];
    bool local_light_active[HENKA_SCENE_MAX_LOCAL_LIGHTS];
    henka_scene_fog_desc fog;
    henka_local_light_extension extended_lights;
    /* Sub-float rounding remainders for continuous playback only. */
    double day_carry, cloud_carry[2];
    henka_precipitation_carry precipitation_carry;
};

/* One atomic scene frame with optional player pose/sprite, optional camera
 * and independently animated existing sprites. No duplicate entity IDs.
 * The player must be an exclusively owned root leaf; other sprite updates
 * change appearance only. All candidates and revision capacity preflight. */
#define HENKA_SCENE_FRAME2D_MAX_SPRITES 32U
typedef struct henka_scene_frame2d_sprite_update {
    henka_entity entity;
    henka_scene_sprite2d sprite;
} henka_scene_frame2d_sprite_update;
henka_result henka_scene_apply_2d_frame(henka_scene* scene,henka_entity player,
    const henka_transform* transform,const henka_scene_sprite2d* sprite,const henka_camera* camera,
    const henka_scene_frame2d_sprite_update* updates,size_t count);

/* Optional root-leaf poses share the exact same publication boundary as
 * sprite appearance and the camera. A pose may target an independently
 * animated sprite, but never the player or a duplicate pose. */
#define HENKA_SCENE_FRAME2D_MAX_POSES 120U
typedef struct henka_scene_frame2d_pose_update {
    henka_entity entity;
    henka_transform transform;
} henka_scene_frame2d_pose_update;
henka_result henka_scene_apply_2d_frame_with_poses(henka_scene* scene,henka_entity player,
    const henka_transform* transform,const henka_scene_sprite2d* sprite,const henka_camera* camera,
    const henka_scene_frame2d_sprite_update* updates,size_t count,
    const henka_scene_frame2d_pose_update* poses,size_t pose_count);

/* Commit one exclusively owned root sprite's prepared gameplay frame.
 * All validation and revision checks precede mutation. The optional camera
 * is committed in the same frame, never as an independent transform writer. */
henka_result henka_scene_apply_player2d_frame(henka_scene* scene,henka_entity entity,
    const henka_transform* transform,const henka_scene_sprite2d* sprite,const henka_camera* camera);

/* Collect an owned, canonical slot-ordered subtree snapshot. The caller
 * releases the returned array with henka_free. Outputs are empty on failure. */
henka_result henka_scene_collect_subtree(
    const henka_scene* scene, henka_entity root, henka_entity** out_entities, size_t* out_count);

/* A borrowed cross-scene transform update used by runtime transactions. The
 * scene module validates every update and every per-scene revision budget
 * before committing any update. Duplicate scene/entity pairs are rejected so
 * the result cannot depend on caller iteration order. */
/* A borrowed mesh replacement used by Prefab source-refresh transactions.
 * The scene owns only the pointer relationship; the mesh owner must outlive
 * the target scene just as it does for the ordinary mesh setter. */
typedef struct henka_scene_entity_mesh_update
{
    bool apply_mesh;
    henka_mesh* mesh;
} henka_scene_entity_mesh_update;

/* A borrowed manager-owned material refresh used by Prefab source updates.
 * The current transaction supports the non-overridden definition state only;
 * explicit asset-backed overrides remain a separate authority boundary until
 * their full override payload can be carried atomically. */
typedef struct henka_scene_entity_material_asset_update
{
    bool apply_asset;
    const henka_material_asset* asset;
    henka_material material;
    uint64_t revision;
    bool overridden;
} henka_scene_entity_material_asset_update;

/* Applies local presentation and borrowed mesh updates as one preflighted
 * transaction. No allocation or fallible setter is required after the first
 * scene field is published. */
henka_result henka_scene_apply_entity_local_mesh_refresh_batch(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    const henka_scene_entity_mesh_update* mesh_updates,
    size_t update_count);
henka_result henka_scene_apply_entity_local_mesh_refresh_with_material_assets_batch(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    const henka_scene_entity_mesh_update* mesh_updates,
    const henka_scene_entity_material_asset_update* material_asset_updates,
    size_t update_count);

/* Commits a fully prepared structural clone into destination without
 * allocating. Surviving active entity slots keep their opaque identity.
 * Additions and removals are allowed. When destination has external physics
 * or audio borrowers, removing or generation-replacing an existing active
 * identity fails closed because Scene cannot prove which entity the external
 * owner references. prepared_source must not itself own external links. */
henka_result henka_scene_replace_contents_structural(
    henka_scene* destination,
    henka_scene* prepared_source);
/* Evaluates the authored incident sun direction without mutating the scene
 * or depending on separately authored directional lighting. */
henka_vec3 henka_scene_environment_evaluate_sun_direction(
    const henka_scene_environment_desc* environment);

/* Shared runtime and scene-document cloud value validation. */
bool henka_scene_cloud_validate(const henka_scene_cloud_desc* cloud);
bool henka_scene_cloud_geometry_validate(henka_scene_cloud_geometry geometry,
    const henka_scene_cloud_desc* cloud);

/* Internal lifetime bridge for runtime owners that borrow a scene link. */
henka_result henka_scene_acquire_physics_link(henka_scene* scene);
void henka_scene_release_physics_link(henka_scene* scene);
henka_result henka_scene_acquire_physics2d_link(henka_scene* scene,const void* owner);
void henka_scene_release_physics2d_link(henka_scene* scene,const void* owner);
henka_result henka_scene_acquire_audio_link(henka_scene* scene);
void henka_scene_release_audio_link(henka_scene* scene);
bool henka_scene_is_destroyed(const henka_scene* scene);
/* Shared broad phase for picking, gameplay and renderer occlusion.
 * The interval includes both the origin and the supplied endpoint. */
bool henka_scene_ray_intersects_bounds(henka_ray ray, henka_bounds bounds,
    float maximum_distance, float* out_distance);

#endif

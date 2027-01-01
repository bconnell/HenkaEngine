#ifndef HENKA_SCENE_H
#define HENKA_SCENE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/camera.h>
#include <henka/math.h>
#include <henka/mesh.h>
#include <henka/result.h>
#include <henka/shader.h>
#include <henka/texture.h>
#include <henka/scene2d.h>

typedef struct henka_scene henka_scene;
typedef struct henka_material_asset henka_material_asset;

/*
 * Opaque generation-checked scene identity. Numeric values are not stable
 * array indexes and must not be decoded by callers.
 */
typedef uint64_t henka_entity;

#define HENKA_INVALID_ENTITY ((henka_entity)0)

typedef enum henka_scene_parenting_mode
{
    HENKA_SCENE_PARENT_KEEP_LOCAL = 0,
    HENKA_SCENE_PARENT_KEEP_WORLD
} henka_scene_parenting_mode;

typedef enum henka_material_type
{
    HENKA_MATERIAL_TYPE_LIT = 0,
    HENKA_MATERIAL_TYPE_UNLIT,
    HENKA_MATERIAL_TYPE_VERTEX_COLOR,
    HENKA_MATERIAL_TYPE_PROCEDURAL_RESERVED,
    HENKA_MATERIAL_TYPE_PARTICLE_SCATTER
} henka_material_type;

typedef enum henka_material_alpha_mode
{
    HENKA_MATERIAL_ALPHA_OPAQUE = 0,
    HENKA_MATERIAL_ALPHA_MASKED,
    HENKA_MATERIAL_ALPHA_BLENDED
} henka_material_alpha_mode;

#define HENKA_MATERIAL_TERRAIN_LAYER_COUNT 4U

typedef struct henka_material_layer
{
    henka_texture* base_color_texture;
    henka_texture* normal_texture;
    henka_texture* metallic_roughness_texture;
    henka_vec4 base_color;
    float metallic;
    float roughness;
    float texture_scale_meters;
    float normal_scale;
} henka_material_layer;

typedef struct henka_material
{
    const char* name;
    henka_material_type type;
    henka_shader* shader;
    henka_texture* base_color_texture;
    henka_texture* normal_texture;
    henka_texture* metallic_roughness_texture;
    henka_texture* occlusion_texture;
    henka_texture* emissive_texture;
    /* glTF texture coordinate set selection; the bounded runtime supports UV0 and UV1. */
    int base_color_uv_set;
    int normal_uv_set;
    int metallic_roughness_uv_set;
    int occlusion_uv_set;
    int emissive_uv_set;
    int transmission_uv_set;
    int thickness_uv_set;
    henka_vec4 base_color;
    henka_vec3 emissive_color;
    float metallic;
    float roughness;
    float specular_factor;
    henka_vec3 specular_color;
    float ior;
    /* Bounded environment-based transmission factor; refraction/layered volume remain renderer work. */
    float transmission;
    /* Optional glTF KHR_materials_transmission scalar texture; manager-owned and
     * sampled as a bounded linear factor in the renderer. */
    henka_texture* transmission_texture;
    /* Bounded glTF volume attenuation controls; refraction and layered volume remain renderer work. */
    float thickness;
    /* Optional glTF KHR_materials_volume thickness data; manager-owned and
     * sampled as a bounded linear scalar in the renderer. */
    henka_texture* thickness_texture;
    float attenuation_distance;
    henka_vec3 attenuation_color;
    /* Runtime-authored bounded direct-light diffusion approximation. This is
     * not a full multi-scatter subsurface profile or diffusion texture. */
    float subsurface;
    henka_vec3 subsurface_color;
    float normal_scale;
    float occlusion_strength;
    float emissive_strength;
    float clearcoat;
    float clearcoat_roughness;
    float alpha_cutoff;
    bool use_texture;
    bool use_lighting;
    bool depth_test;
    henka_material_alpha_mode alpha_mode;
    bool double_sided;
    bool cast_shadows;
    bool receive_shadows;
    henka_vec3 sheen_color;
    float sheen_roughness;
    bool terrain_layers_enabled;
    henka_material_layer terrain_layers[HENKA_MATERIAL_TERRAIN_LAYER_COUNT];
} henka_material;

typedef struct henka_scene_object_info
{
    henka_entity entity;
    const char* name;
    const char* tag;
    bool visible;
    bool has_bounds;
    henka_bounds local_bounds;
    henka_transform transform;
    bool renderer_enabled;
} henka_scene_object_info;

typedef struct henka_interaction_desc
{
    bool enabled;
    float max_distance;
    const char* prompt;
} henka_interaction_desc;

/* A complete presentation update for one live scene entity. All pointer
 * values are borrowed for the duration of the call. The scene validates and
 * prepares every fallible allocation before publishing any field or revision,
 * so callers do not need an allocating rollback path. Name changes are
 * included in the same atomic update but do not consume render revisions.
 * Renderer enablement is applied when apply_renderer_enabled is true. */
typedef struct henka_scene_entity_presentation_update
{
    const char* name;
    henka_transform transform;
    bool visible;
    henka_interaction_desc interaction;
    bool apply_material;
    henka_material material;
    bool apply_renderer_enabled;
    bool renderer_enabled;
    bool apply_interaction_proxy_parent;
    henka_entity interaction_proxy_parent;
} henka_scene_entity_presentation_update;

typedef enum henka_scene_environment_mode
{
    HENKA_SCENE_ENVIRONMENT_GRADIENT = 0,
    HENKA_SCENE_ENVIRONMENT_HDRI,
    HENKA_SCENE_ENVIRONMENT_PROCEDURAL
} henka_scene_environment_mode;

typedef enum henka_scene_environment_preset
{
    HENKA_SCENE_ENVIRONMENT_PRESET_CLEAR_MIDDAY = 0,
    HENKA_SCENE_ENVIRONMENT_PRESET_GOLDEN_HOUR,
    HENKA_SCENE_ENVIRONMENT_PRESET_MOONLIT_NIGHT,
    HENKA_SCENE_ENVIRONMENT_PRESET_ALIEN_HAZE,
    HENKA_SCENE_ENVIRONMENT_PRESET_COUNT
} henka_scene_environment_preset;

typedef struct henka_scene_atmosphere_desc
{
    float rayleigh_scattering;
    float mie_scattering;
    float mie_anisotropy;
    float density;
    float turbidity;
    float ozone_absorption;
    float atmosphere_height;
    float planet_radius;
    henka_vec3 ground_albedo;
    float horizon_intensity;
} henka_scene_atmosphere_desc;

typedef struct henka_scene_sun_desc
{
    bool enabled;
    bool manual_direction;
    henka_vec3 direction;
    henka_vec3 color;
    float intensity;
    float angular_radius;
} henka_scene_sun_desc;

typedef struct henka_scene_moon_desc
{
    bool enabled;
    bool manual_direction;
    henka_vec3 direction;
    henka_vec3 color;
    float intensity;
    float angular_radius;
} henka_scene_moon_desc;

typedef struct henka_scene_stars_desc
{
    bool enabled;
    float intensity;
    float rotation;
} henka_scene_stars_desc;

/* A world-space volumetric cloud slab. Offset is periodic in [0,256)
 * noise cells; wind is world units per simulated second. An all-zero
 * descriptor means disabled and unauthored. Persisted in HSCN v18. */
typedef struct henka_scene_cloud_desc
{
    bool enabled;
    float coverage;
    float density;
    float base_height;
    float thickness;
    float horizontal_scale;
    henka_vec2 wind;
    henka_vec2 offset;
    float shadow_strength;
} henka_scene_cloud_desc;

/* Value-owned weather presentation. Rain/snow/storm strength in [0,1].
 * Wind is world units per second. Rain and snow offsets are periodic world
 * cells in [0,256); storm phase is seconds in [0,16). Authored initial values
 * can be persisted independently of runtime advancement in HSCN v30.
 * Zero initialization disables every effect. */
typedef struct henka_scene_precipitation_desc
{
    float rain;
    float snow;
    henka_vec2 wind;
    henka_vec3 rain_offset;
    henka_vec3 snow_offset;
    float storm_strength;
    float storm_phase;
} henka_scene_precipitation_desc;

/* Opt-in curved shell in world metres, centered at (0,-planet_radius*1000,0).
 * Legacy files and zero-initialized environments retain planar cloud geometry. */
typedef enum henka_scene_cloud_geometry
{
    HENKA_SCENE_CLOUD_GEOMETRY_PLANAR = 0,
    HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL = 1
} henka_scene_cloud_geometry;

typedef struct henka_scene_environment_desc
{
    henka_vec3 ground_color;
    henka_vec3 horizon_color;
    henka_vec3 zenith_color;
    float intensity;
    /* Borrowed linear HDR equirectangular texture; the scene does not own it. */
    henka_texture* hdr_texture;
    float hdr_rotation;
    henka_scene_environment_mode mode;
    henka_scene_atmosphere_desc atmosphere;
    henka_scene_sun_desc sun;
    henka_scene_moon_desc moon;
    henka_scene_stars_desc stars;
    float time_of_day_hours;
    float day_length_seconds;
    float time_scale;
    bool time_of_day_enabled;
    henka_scene_cloud_desc clouds;
    /* Optional atmospheric extinction per world unit; zero disables it. */
    float aerial_perspective_density;
    /* Fraction of the lunar disc in darkness [0,1]. Zero preserves the
     * legacy full disc. Moon intensity denotes full-disc radiance. */
    float moon_dark_fraction;
    henka_scene_cloud_geometry cloud_geometry;
} henka_scene_environment_desc;

#define HENKA_SCENE_MAX_REFLECTION_PROBES 8U

typedef struct henka_scene_reflection_probe_desc
{
    henka_vec3 position;
    henka_vec3 extents;
    float influence;
    bool enabled;
    bool box_projection;
} henka_scene_reflection_probe_desc;

#define HENKA_SCENE_MAX_LOD_LEVELS 3U

typedef struct henka_scene_lod_desc
{
    uint32_t level_count;
    henka_mesh* meshes[HENKA_SCENE_MAX_LOD_LEVELS];
    float max_distances[HENKA_SCENE_MAX_LOD_LEVELS];
} henka_scene_lod_desc;

#define HENKA_SCENE_MAX_LOCAL_LIGHTS 4U

typedef enum henka_scene_light_type
{
    HENKA_SCENE_LIGHT_POINT = 0,
    HENKA_SCENE_LIGHT_SPOT
} henka_scene_light_type;

/* Optional optical upper-cutoff relative to the spot axis. When enabled,
 * up is a unit vector perpendicular to direction. Angles are signed
 * radians, with fade_start strictly below fade_end. Disabled is circular. */
typedef struct henka_scene_spot_cutoff
{
    bool enabled;
    henka_vec3 up;
    float fade_start_radians;
    float fade_end_radians;
} henka_scene_spot_cutoff;

typedef struct henka_scene_light_desc
{
    henka_scene_light_type type;
    henka_vec3 position;
    henka_vec3 direction;
    henka_vec3 color;
    float intensity;
    float range;
    float inner_cone_cosine;
    float outer_cone_cosine;
    bool enabled;
    henka_scene_spot_cutoff upper_cutoff;
} henka_scene_light_desc;

/* Sparse active entries beyond the four historical inline slots. The
 * descriptor value owns no external resources. */
typedef struct henka_scene_light_entry
{
    uint32_t index;
    henka_scene_light_desc light;
} henka_scene_light_entry;
typedef enum henka_scene_fog_mode
{
    HENKA_SCENE_FOG_LINEAR = 0,
    HENKA_SCENE_FOG_EXPONENTIAL,
    HENKA_SCENE_FOG_EXPONENTIAL_SQUARED
} henka_scene_fog_mode;

typedef struct henka_scene_fog_desc
{
    bool enabled;
    henka_scene_fog_mode mode;
    henka_vec3 color;
    float start_distance;
    float end_distance;
    float density;
} henka_scene_fog_desc;

/* Value-owned local lighting and reflection-probe configuration. Renderer
 * capture textures remain derived runtime resources and are not serialized. */
typedef struct henka_scene_render_resources
{
    henka_scene_light_desc local_lights[HENKA_SCENE_MAX_LOCAL_LIGHTS];
    bool local_light_active[HENKA_SCENE_MAX_LOCAL_LIGHTS];
    henka_scene_reflection_probe_desc reflection_probes[HENKA_SCENE_MAX_REFLECTION_PROBES];
    bool reflection_probe_active[HENKA_SCENE_MAX_REFLECTION_PROBES];
} henka_scene_render_resources;

/* Value-owned scene lighting and fog settings. Runtime resources are not
 * referenced, so the descriptor is safe to copy into authored documents. */
typedef struct henka_scene_render_settings
{
    henka_vec3 light_direction;
    henka_vec3 light_color;
    float light_intensity;
    henka_vec3 ambient_color;
    henka_scene_fog_desc fog;
} henka_scene_render_settings;

typedef enum henka_scene_entity_flags
{
    HENKA_SCENE_ENTITY_FLAG_NONE = 0,
    HENKA_SCENE_ENTITY_FLAG_HELPER = 1 << 0,
    HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED = 1 << 1
} henka_scene_entity_flags;

typedef enum henka_interaction_result
{
    HENKA_INTERACTION_RESULT_UNAVAILABLE = 0,
    HENKA_INTERACTION_RESULT_DISABLED,
    HENKA_INTERACTION_RESULT_OUT_OF_RANGE,
    HENKA_INTERACTION_RESULT_AVAILABLE
} henka_interaction_result;

const char* henka_material_type_get_label(henka_material_type type);
/* Validates material type, scalar, UV, alpha, and terrain-layer values without renderer-owned resources. */
henka_result henka_material_validate_values(const henka_material* material);
henka_result henka_material_validate(const henka_material* material);
/* Exact active terrain definition equality; disabled layers have no active
 * authority. Compare both scalar values and borrowed texture identities. */
bool henka_material_terrain_layers_equal(const henka_material* left, const henka_material* right);
henka_result henka_material_describe(const henka_material* material, char* buffer, size_t buffer_size);
henka_material henka_material_default(void);
henka_material henka_material_terrain_default(void);
/* Depth-tested, alpha-blended isotropic single-scattering particles using
 * the explicit shared material shader capability; no emissive shortcut. */
henka_material henka_material_particle_scatter_default(void);
henka_scene_environment_desc henka_scene_environment_default(void);
/* Returns usable cloud parameters, initially disabled. Assign to the scene
 * environment and enable explicitly. HSCN v18 serializes these values. */
henka_scene_cloud_desc henka_scene_cloud_default(void);
henka_scene_render_settings henka_scene_render_settings_default(void);
henka_result henka_scene_render_settings_validate(
    const henka_scene_render_settings* settings);
henka_scene_render_resources henka_scene_render_resources_default(void);
henka_result henka_scene_render_resources_validate(
    const henka_scene_render_resources* resources);
const char* henka_scene_environment_preset_get_label(
    henka_scene_environment_preset preset);
henka_result henka_scene_create(henka_scene** out_scene);
/* Creates an independent scene state while borrowing renderer-owned mesh,
 * texture, shader, and material-asset resources from the source scene. Entity
 * slot generations and public scene state are preserved, so generation-checked
 * handles remain meaningful in the clone. */
henka_result henka_scene_clone(
    const henka_scene* source,
    henka_scene** out_clone);
/* Replaces destination with a validated clone whose entity slot identities
 * match destination. The operation performs no allocation and preserves
 * destination's external physics/audio links, so it is suitable for an
 * already-prepared transaction commit. */
henka_result henka_scene_replace_contents(
    henka_scene* destination,
    henka_scene* prepared_source);
void henka_scene_destroy(henka_scene* scene);
/* Returns the monotonically changing scene render revision.  Any public scene
 * mutation that can change visible geometry, transforms, materials, bounds,
 * visibility, or render settings advances this revision.  Revision
 * exhaustion is a fail-closed limit: a mutation that would exceed the
 * revision watermark is rejected or ignored according to the mutator's
 * return contract, and the existing scene state remains live. */
uint64_t henka_scene_get_render_revision(const henka_scene* scene);
/* Reports whether a bounded caller-side transaction can perform the requested
 * number of visible scene mutations without exhausting either monotonic
 * revision watermark.  This is a preflight check; it does not reserve the
 * capacity or mutate the scene. */
bool henka_scene_has_render_revision_capacity(
    const henka_scene* scene,
    uint64_t mutation_count);
henka_entity henka_scene_create_entity(henka_scene* scene);
henka_entity henka_scene_create_entity_named(henka_scene* scene, const char* name);
void henka_scene_destroy_entity(henka_scene* scene, henka_entity entity);
bool henka_scene_is_entity_valid(const henka_scene* scene, henka_entity entity);
bool henka_scene_is_entity_visible(const henka_scene* scene, henka_entity entity);
/* Live selection eligibility identity. Changes only when visibility or the
 * helper role changes; does not add another scene revision. Zero is invalid. */
uint64_t henka_scene_get_entity_selection_revision(const henka_scene* scene, henka_entity entity);
bool henka_scene_is_entity_renderer_enabled(
    const henka_scene* scene,
    henka_entity entity);
size_t henka_scene_get_entity_count(const henka_scene* scene);
henka_entity henka_scene_get_entity_at_index(const henka_scene* scene, size_t index);
const char* henka_scene_get_entity_name(const henka_scene* scene, henka_entity entity);
const char* henka_scene_get_entity_tag(const henka_scene* scene, henka_entity entity);
henka_result henka_scene_find_entity_by_name(const henka_scene* scene, const char* name, henka_entity* out_entity);
henka_result henka_scene_find_entity_by_tag(const henka_scene* scene, const char* tag, henka_entity* out_entity);
henka_result henka_scene_get_entity_info(const henka_scene* scene, henka_entity entity, henka_scene_object_info* out_info);
henka_result henka_scene_get_entity_transform(const henka_scene* scene, henka_entity entity, henka_transform* out_transform);
henka_result henka_scene_get_entity_local_transform(
    const henka_scene* scene,
    henka_entity entity,
    henka_transform* out_transform);
henka_result henka_scene_get_entity_world_transform(
    const henka_scene* scene,
    henka_entity entity,
    henka_transform* out_transform);
henka_result henka_scene_get_entity_parent(
    const henka_scene* scene,
    henka_entity entity,
    henka_entity* out_parent);
/* Enumerates direct children in deterministic storage order. Passing
 * HENKA_INVALID_ENTITY selects root entities. */
henka_result henka_scene_get_entity_child_count(
    const henka_scene* scene,
    henka_entity parent,
    size_t* out_count);
henka_result henka_scene_get_entity_child_at_index(
    const henka_scene* scene,
    henka_entity parent,
    size_t index,
    henka_entity* out_child);
/* O(1) traversal of the same deterministic sibling order as child_at_index.
 * End of a live sibling list returns HENKA_SUCCESS with HENKA_INVALID_ENTITY.
 * Invalid/stale input clears the output and returns an error. */
henka_result henka_scene_get_entity_next_sibling(
    const henka_scene* scene,
    henka_entity entity,
    henka_entity* out_next);
/* Reparents a subtree transactionally. KEEP_LOCAL preserves the child's local
 * transform; KEEP_WORLD preserves its current world transform. The bounded
 * v1 TRS model rejects parent scales that would require shear representation. */
henka_result henka_scene_set_entity_parent(
    henka_scene* scene,
    henka_entity entity,
    henka_entity parent,
    henka_scene_parenting_mode mode);
henka_result henka_scene_set_entity_local_transform(
    henka_scene* scene,
    henka_entity entity,
    henka_transform transform);
henka_result henka_scene_get_entity_mesh(const henka_scene* scene, henka_entity entity, henka_mesh** out_mesh);
henka_result henka_scene_get_entity_material(const henka_scene* scene, henka_entity entity, henka_material* out_material);
/* Borrowed manager-owned definition identity, when the effective material
 * originated from an asset-manager material definition. */
henka_result henka_scene_get_entity_material_asset(
    const henka_scene* scene,
    henka_entity entity,
    const henka_material_asset** out_asset);
/* Returns the borrowed material definition revision and whether the entity's
 * effective material contains explicit overrides over that definition. */
henka_result henka_scene_get_entity_material_asset_state(
    const henka_scene* scene,
    henka_entity entity,
    uint64_t* out_revision,
    bool* out_overridden);
henka_result henka_scene_get_entity_local_bounds(const henka_scene* scene, henka_entity entity, henka_bounds* out_bounds);
henka_result henka_scene_get_entity_world_bounds(const henka_scene* scene, henka_entity entity, henka_bounds* out_bounds);
henka_result henka_scene_get_entity_interaction(const henka_scene* scene, henka_entity entity, henka_interaction_desc* out_interaction);
henka_result henka_scene_get_entity_interaction_proxy_parent(const henka_scene* scene,henka_entity entity,henka_entity* out_parent);
henka_result henka_scene_get_entity_flags(const henka_scene* scene, henka_entity entity, uint32_t* out_flags);
/* Returns the user-facing logical owner for a render child. New entities own
 * themselves until an importer or editor assigns a valid owner. */
henka_result henka_scene_get_entity_selection_owner(
    const henka_scene* scene,
    henka_entity entity,
    henka_entity* out_owner);
/* Assigns a valid scene entity as the logical selection owner for one render
 * entity. Passing the entity itself restores self ownership. A distinct owner
 * must already be a valid logical selection root. Ownership does not remove
 * child identity or alter rendering. */
henka_result henka_scene_set_entity_selection_owner(
    henka_scene* scene,
    henka_entity entity,
    henka_entity owner);

/* Value-owned sprite presentation on a generation-checked scene entity.
 * The ordinary scene world transform remains the sole spatial authority.
 * Resource keys are caller-resolved identities, not owned GPU handles.
 * Authored sprite values persist separately; runtime resource keys are not serialized. */
typedef struct henka_scene_sprite2d
{
    henka_sprite2d_region region;
    henka_vec4 tint;
    uint64_t texture_key, material_key;
    int32_t layer, order;
} henka_scene_sprite2d;

/* NULL clears the component. Equivalent values and absent clears are
 * successful no-ops. Invalid inputs or revision exhaustion change nothing. */
henka_result henka_scene_set_entity_sprite2d(henka_scene* scene, henka_entity entity,
    const henka_scene_sprite2d* sprite);
bool henka_scene_has_entity_sprite2d(const henka_scene* scene, henka_entity entity);
/* An absent component returns INVALID_STATE without changing output. */
henka_result henka_scene_get_entity_sprite2d(const henka_scene* scene, henka_entity entity,
    henka_scene_sprite2d* out_sprite);

/* Shared runtime pose admission, including the existing planar domain.
 * This does not allocate, mutate a scene, or impose geometry-size limits. */
henka_result henka_scene_transform_validate(henka_transform transform);
/* Shared parent admission for the bounded TRS hierarchy. Signed uniform
 * scale follows the runtime tolerance; nonuniform parent scale is rejected. */
henka_result henka_scene_parent_transform_validate(henka_transform transform);
henka_result henka_scene_set_entity_transform(henka_scene* scene, henka_entity entity, henka_transform transform);
/* Publish an exact set of world-space transforms as one preflighted
 * transaction. Duplicate entity links, invalid hierarchy or allocation
 * failure leave the entire batch unchanged. */
typedef struct henka_scene_entity_transform_update
{
    henka_scene* scene;
    henka_entity entity;
    henka_transform transform;
} henka_scene_entity_transform_update;
henka_result henka_scene_apply_entity_transform_updates(
    const henka_scene_entity_transform_update* updates,size_t update_count);
/* Applies name, transform, visibility, renderer enablement, interaction, and
 * optionally inline material state as one preflighted scene transaction. */
henka_result henka_scene_apply_entity_presentation(
    henka_scene* scene,
    henka_entity entity,
    const henka_scene_entity_presentation_update* update);
/* Applies a set of presentation updates as one scene transaction.
 * Each supplied world transform is relative to the simultaneous candidate
 * hierarchy, irrespective of input order. Unlisted descendants retain local
 * transforms. Every fallible allocation and component validation precedes
 * publication; a failure leaves the scene untouched. */
henka_result henka_scene_apply_entity_presentation_batch(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    size_t update_count);
/* Applies the same preflighted presentation transaction when each input
 * transform is local to its entity's candidate parent. */
henka_result henka_scene_apply_entity_local_presentation_batch(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    size_t update_count);
henka_result henka_scene_translate_entity(henka_scene* scene, henka_entity entity, henka_vec3 delta);
henka_result henka_scene_rotate_entity(henka_scene* scene, henka_entity entity, henka_quat delta_rotation);
henka_result henka_scene_scale_entity(henka_scene* scene, henka_entity entity, henka_vec3 scale_multiplier);
henka_result henka_scene_set_entity_mesh(henka_scene* scene, henka_entity entity, henka_mesh* mesh);
/* Atomic publication of caller-owned render meshes and their matching local
 * bounds. Changes must be in ascending unique live entity-ID order; this
 * permits allocation-free linear preflight. No mesh ownership is transferred.
 * All geometry and revisions remain unchanged if any change is invalid.
 * A nonempty successful batch advances scene/content revision once. */
typedef struct henka_scene_geometry_change
{
    henka_entity entity;
    henka_mesh* mesh;
    henka_bounds bounds;
} henka_scene_geometry_change;
henka_result henka_scene_set_geometry_batch(henka_scene* scene,
    const henka_scene_geometry_change* changes, size_t count);
henka_result henka_scene_clear_entity_mesh(henka_scene* scene, henka_entity entity);
henka_result henka_scene_set_entity_material(henka_scene* scene, henka_entity entity, henka_material material);
/* Associates a borrowed manager-owned definition with the entity. Passing
 * NULL clears the association without changing the effective material. */
henka_result henka_scene_set_entity_material_asset(
    henka_scene* scene,
    henka_entity entity,
    const henka_material_asset* asset);
/* Applies a borrowed manager-owned definition plus an explicit instance
 * override as one preflighted visible mutation. The definition and its
 * dependencies remain borrowed; allocation or revision-capacity failure
 * leaves the entity and both scene revision watermarks unchanged. */
henka_result henka_scene_apply_material_asset_override(
    henka_scene* scene,
    henka_entity entity,
    const henka_material_asset* asset,
    henka_material material);
henka_result henka_scene_set_entity_name(henka_scene* scene, henka_entity entity, const char* name);
henka_result henka_scene_set_entity_tag(henka_scene* scene, henka_entity entity, const char* tag);
henka_result henka_scene_set_entity_visible(henka_scene* scene, henka_entity entity, bool visible);
henka_result henka_scene_set_entity_renderer_enabled(
    henka_scene* scene,
    henka_entity entity,
    bool enabled);
henka_result henka_scene_set_entity_local_bounds(henka_scene* scene, henka_entity entity, henka_bounds bounds);
henka_result henka_scene_clear_entity_local_bounds(henka_scene* scene, henka_entity entity);
henka_result henka_scene_set_entity_interaction(henka_scene* scene, henka_entity entity, const henka_interaction_desc* interaction);
/* Explicit noninteractive decorative hit delegation to the current direct
 * parent only. A graphical child must be a rendered mesh to activate.
 * A nonzero generation-checked parent remains pinned; clear
 * before changing ownership. Zero removes delegation. */
henka_result henka_scene_set_entity_interaction_proxy_parent(henka_scene* scene,henka_entity entity,henka_entity parent);
henka_result henka_scene_set_entity_flags(henka_scene* scene, henka_entity entity, uint32_t flags);
bool henka_scene_is_entity_helper(const henka_scene* scene, henka_entity entity);
bool henka_scene_is_entity_transform_locked(const henka_scene* scene, henka_entity entity);
henka_interaction_result henka_scene_can_interact(const henka_scene* scene, henka_entity entity, henka_vec3 observer_position);
/* Any finite nonzero ray direction is normalized; hit distance is in world units. */
henka_result henka_scene_pick_entity(const henka_scene* scene, henka_ray ray, henka_entity* out_entity, float* out_distance);
/* Client renderer geometry visibility. Samples use normalized world-space
 * rays and strictly positive maximum distances to the target component.
 * Opaque, depth-tested, render-enabled unrelated meshes only; helpers,
 * the target's logical owner and the optional editor floor are excluded.
 * Transparent/masked/transmissive surfaces are intentionally nonblocking.
 * Returns an error if geometry cannot be inspected; outputs on failure are
 * not authoritative. The headless runtime returns HENKA_ERROR_RENDERER with
 * conservative occluded outputs. No persistent CPU mesh copy is retained. */
typedef struct henka_scene_occlusion_sample
{
    henka_ray ray;
    float maximum_distance;
    bool occluded;
} henka_scene_occlusion_sample;
henka_result henka_scene_test_opaque_occlusion(
    const henka_scene* scene, const henka_camera* camera, henka_entity target,
    henka_entity excluded, henka_scene_occlusion_sample* samples, size_t count);

/* Resolve the nearest visible non-helper gameplay hit. Rendered triangles
 * refine broad-phase bounds in graphical builds; nearer real geometry
 * blocks interaction. Mesh-less/headless proxies retain bounds. Renderer-disabled
 * noninteractive logic/trigger volumes do not block gameplay targeting;
 * explicitly interactive renderer-disabled proxies remain eligible.
 * Ordinary scene picking and physics/trigger behavior are unchanged.
 * A nearest noninteractive hit delegates only when explicitly pinned to
 * its live direct parent; a hidden, invalid, helper, excluded or disabled
 * parent cannot be activated. No ancestor traversal or unrelated click-through.
 * Actor exclusion is optional; the
 * independent observer position controls authored range. Only AVAILABLE
 * publishes an entity; other outcomes leave it invalid. Geometry read
 * failure leaves interaction unavailable; no click-through fallback. */
henka_interaction_result henka_scene_query_interaction(
    const henka_scene* scene, henka_ray ray, henka_entity excluded_actor,
    henka_vec3 observer_position, henka_entity* out_target);
/* Availability-only projection of the exact interaction resolver for HUD
 * polling. If no enabled, in-range, visible non-helper candidate bounds
 * intersect the ray, no evaluated mesh read is needed. Otherwise the full
 * authoritative resolver selects the exact nearer hit and blockers. False
 * includes all non-AVAILABLE outcomes and leaves out_target invalid; use
 * henka_scene_query_interaction to preserve explicit action failure reasons. */
bool henka_scene_find_available_interaction(const henka_scene* scene,
    henka_ray ray, henka_entity excluded_actor, henka_vec3 observer_position, henka_entity* out_target);
/* Identical camera values are a successful no-op and do not advance the scene revision. */
henka_result henka_scene_set_camera(henka_scene* scene, const henka_camera* camera);
henka_result henka_scene_get_camera(const henka_scene* scene, henka_camera* out_camera);
/* Applies direct lighting and fog as one value-only scene mutation. The
 * direction is normalized before storage; invalid or exhausted updates fail
 * without changing the scene. */
henka_result henka_scene_set_render_settings(
    henka_scene* scene,
    henka_scene_render_settings settings);
henka_result henka_scene_get_render_settings(
    const henka_scene* scene,
    henka_scene_render_settings* out_settings);
/* Applies value-owned local lights and probe volumes as one visible scene
 * mutation. Captured GPU resources are rebuilt by the renderer as needed. */
henka_result henka_scene_set_render_resources(
    henka_scene* scene,
    henka_scene_render_resources resources);
henka_result henka_scene_get_render_resources(
    const henka_scene* scene,
    henka_scene_render_resources* out_resources);
void henka_scene_set_light_direction(henka_scene* scene, henka_vec3 light_direction);
void henka_scene_set_light_color(henka_scene* scene, henka_vec3 light_color);
void henka_scene_set_light_intensity(henka_scene* scene, float light_intensity);
void henka_scene_set_ambient_color(henka_scene* scene, henka_vec3 ambient_color);
henka_result henka_scene_set_environment(
    henka_scene* scene,
    henka_scene_environment_desc environment);
/* Applies a bounded built-in environment starting point through the same
 * transactional environment setter. The preset is not retained as hidden
 * state; the resulting descriptor remains ordinarily editable and serializable. */
henka_result henka_scene_set_environment_preset(
    henka_scene* scene,
    henka_scene_environment_preset preset);
/* Applies a caller-driven weather blend to the current procedural scene.
 * Only cloud and aerial-extinction values change. Both endpoints must be
 * valid; factor is finite in [0,1]. Exact endpoints are preserved.
 * Intermediate cloud phases use the shortest periodic arc. No clock,
 * allocation, hidden transition state or texture ownership is introduced. */
henka_result henka_scene_blend_weather(
    henka_scene* scene,
    const henka_scene_environment_desc* from,
    const henka_scene_environment_desc* to,
    float factor);
henka_result henka_scene_get_environment(
    const henka_scene* scene,
    henka_scene_environment_desc* out_environment);
/* Advances deterministic environment time without requiring a renderer. The
 * scene sun and direct-light state are updated transactionally. */
henka_result henka_scene_advance_environment_time(
    henka_scene* scene,
    float delta_seconds);
/* Runtime precipitation is value-owned and cloned with a scene. Applications
 * drive the independent clock explicitly, even with paused solar time.
 * No allocation, implicit wall clock or collision. The Scene Document owns
 * authored initial values; advancing a Play clone does not change them. */
bool henka_scene_precipitation_is_valid(const henka_scene_precipitation_desc* precipitation);
henka_result henka_scene_set_precipitation(
    henka_scene* scene, henka_scene_precipitation_desc precipitation);
henka_result henka_scene_get_precipitation(
    const henka_scene* scene, henka_scene_precipitation_desc* out_precipitation);
henka_result henka_scene_advance_precipitation(
    henka_scene* scene, float delta_seconds);

/* Caller-owned, seekable weather animation. Ticks have caller-defined units.
 * Keys are strictly increasing, first tick zero; outgoing interpolation
 * belongs to the left key. A nonzero loop_period must exceed the last key
 * and interpolates the final key back to the first across the seam.
 * No implicit time, texture ownership or allocation. */
#define HENKA_SCENE_MAX_WEATHER_KEYS 256U
typedef struct henka_scene_weather_state {
    henka_scene_cloud_desc clouds;
    float aerial_perspective_density;
    henka_scene_precipitation_desc precipitation;
} henka_scene_weather_state;
typedef enum henka_scene_weather_curve {
    HENKA_SCENE_WEATHER_HOLD=0,
    HENKA_SCENE_WEATHER_LINEAR,
    HENKA_SCENE_WEATHER_SMOOTH
} henka_scene_weather_curve;
typedef struct henka_scene_weather_key {
    uint64_t tick;
    henka_scene_weather_state state;
    henka_scene_weather_curve curve;
} henka_scene_weather_key;
/* Full track validation precedes sampling. Exact authored keys are returned
 * unchanged; beyond the final key a nonlooping track clamps. Periodic
 * phases travel the shortest arc, with half-period ties following sign.
 * Output remains unchanged on invalid input. */
henka_result henka_scene_weather_sample(const henka_scene_weather_key* keys,
    size_t count,uint64_t loop_period,uint64_t tick,henka_scene_weather_state* out);
/* Transactionally publish cloud, haze and precipitation in one scene
 * revision without changing solar time, optics, lighting or HDR ownership.
 * Procedural scenes only. Identical samples are revision no-ops. */
henka_result henka_scene_apply_weather(henka_scene* scene,const henka_scene_weather_state* weather);
henka_result henka_scene_get_weather(const henka_scene* scene,henka_scene_weather_state* out);
henka_result henka_scene_apply_weather_track(henka_scene* scene,const henka_scene_weather_key* keys,
    size_t count,uint64_t loop_period,uint64_t tick);
henka_result henka_scene_add_reflection_probe(
    henka_scene* scene,
    henka_scene_reflection_probe_desc probe,
    uint32_t* out_probe_index);
henka_result henka_scene_update_reflection_probe(
    henka_scene* scene,
    uint32_t probe_index,
    henka_scene_reflection_probe_desc probe);
henka_result henka_scene_remove_reflection_probe(
    henka_scene* scene,
    uint32_t probe_index);
henka_result henka_scene_get_reflection_probe(
    const henka_scene* scene,
    uint32_t probe_index,
    henka_scene_reflection_probe_desc* out_probe);
henka_result henka_scene_set_entity_lod(
    henka_scene* scene,
    henka_entity entity,
    henka_scene_lod_desc lod);
henka_result henka_scene_get_entity_lod(
    const henka_scene* scene,
    henka_entity entity,
    henka_scene_lod_desc* out_lod);
/* Legacy render_resources get/set projects only slots 0..3; replacing it
 * never removes extended lights. Borrowed sorted extension remains valid
 * until the next light mutation or scene destruction. */
henka_result henka_scene_get_extended_lights(const henka_scene* scene,
    const henka_scene_light_entry** out_entries,size_t* out_count);
henka_result henka_scene_set_extended_lights(henka_scene* scene,
    const henka_scene_light_entry* entries,size_t count);
size_t henka_scene_get_light_count(const henka_scene* scene);
henka_result henka_scene_add_light(
    henka_scene* scene,
    henka_scene_light_desc light,
    uint32_t* out_light_index);
henka_result henka_scene_update_light(
    henka_scene* scene,
    uint32_t light_index,
    henka_scene_light_desc light);
/* A pose-only compare-and-swap for sorted existing light slots. Expected
 * is the exact descriptor obtained from get_light. Desired direction must
 * already be unit length within float representation tolerance (so exact
 * previously admitted snapshots can be restored without renormalization).
 * All entries validate before publication; no allocation, slot creation,
 * removal or photometry mutation. One render revision for actual changes. */
typedef struct henka_scene_light_pose_update
{
    uint32_t index;
    henka_scene_light_desc expected;
    henka_vec3 position,direction;
    henka_vec3 upper_cutoff_up; /* Canonical opt-in frame; zero if disabled. */
} henka_scene_light_pose_update;
henka_result henka_scene_validate_light_pose_updates(const henka_scene* scene,
    const henka_scene_light_pose_update* updates,size_t count);
henka_result henka_scene_update_light_poses(henka_scene* scene,
    const henka_scene_light_pose_update* updates,size_t count);

henka_result henka_scene_remove_light(
    henka_scene* scene,
    uint32_t light_index);
henka_result henka_scene_get_light(
    const henka_scene* scene,
    uint32_t light_index,
    henka_scene_light_desc* out_light);
henka_result henka_scene_set_fog(henka_scene* scene, henka_scene_fog_desc fog);
henka_result henka_scene_get_fog(
    const henka_scene* scene,
    henka_scene_fog_desc* out_fog);

#endif

#ifndef HENKA_SCENE_DOCUMENT_H
#define HENKA_SCENE_DOCUMENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/math.h>
#include <henka/weather_track.h>
#include <henka/audio.h>
#include <henka/camera.h>
#include <henka/physics.h>
#include <henka/physics2d.h>
#include <henka/scene2d_runtime.h>
#include <henka/result.h>
#include <henka/scene.h>
#include <henka/script.h>

#define HENKA_SCENE_DOCUMENT_FORMAT_VERSION UINT32_C(38)
#define HENKA_SCENE_DOCUMENT_WEATHER_BINDING_FORMAT_VERSION UINT32_C(38)
#define HENKA_SCENE_DOCUMENT_MATERIAL_TRIANGLE_FORMAT_VERSION UINT32_C(37)
#define HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_FORMAT_VERSION UINT32_C(36)
#define HENKA_SCENE_DOCUMENT_NATIVE_TRIANGLE_FORMAT_VERSION UINT32_C(35)
#define HENKA_SCENE_DOCUMENT_DESCRIPTOR_FORMAT_VERSION UINT32_C(34)
#define HENKA_SCENE_DOCUMENT_HINGED_DOOR_FORMAT_VERSION UINT32_C(33)
#define HENKA_SCENE_DOCUMENT_ORIENTED_BOX_FORMAT_VERSION UINT32_C(32)
#define HENKA_SCENE_DOCUMENT_INTERACTION_PROXY_FORMAT_VERSION UINT32_C(31)
#define HENKA_SCENE_DOCUMENT_PRECIPITATION_FORMAT_VERSION UINT32_C(30)
#define HENKA_SCENE_DOCUMENT_EXTENDED_LIGHT_FORMAT_VERSION UINT32_C(29)
#define HENKA_SCENE_DOCUMENT_INLINE_LIGHT_FORMAT_VERSION UINT32_C(28)
#define HENKA_SCENE_DOCUMENT_NATIVE_METADATA_FORMAT_VERSION UINT32_C(28)
#define HENKA_SCENE_DOCUMENT_PHYSICS2D_FORMAT_VERSION UINT32_C(27)
#define HENKA_SCENE_DOCUMENT_PASSIVE_ANIMATION2D_FORMAT_VERSION UINT32_C(26)
#define HENKA_SCENE_DOCUMENT_PARTICLE2D_FORMAT_VERSION UINT32_C(25)
#define HENKA_SCENE_DOCUMENT_CAMERA_PRESENTATION2D_FORMAT_VERSION UINT32_C(24)
#define HENKA_SCENE_DOCUMENT_PLAYER2D_FORMAT_VERSION UINT32_C(23)
#define HENKA_SCENE_DOCUMENT_TILESET2D_FORMAT_VERSION UINT32_C(22)
#define HENKA_SCENE_DOCUMENT_TILEMAP2D_FORMAT_VERSION UINT32_C(21)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V19 UINT32_C(19)
#define HENKA_SCENE_DOCUMENT_SPRITE2D_FORMAT_VERSION UINT32_C(20)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V18 UINT32_C(18)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V17 UINT32_C(17)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V16 UINT32_C(16)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V15 UINT32_C(15)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V14 UINT32_C(14)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V13 UINT32_C(13)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V12 UINT32_C(12)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V11 UINT32_C(11)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V10 UINT32_C(10)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V9 UINT32_C(9)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V8 UINT32_C(8)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V7 UINT32_C(7)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V6 UINT32_C(6)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V5 UINT32_C(5)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V4 UINT32_C(4)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V3 UINT32_C(3)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V2 UINT32_C(2)
#define HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION UINT32_C(1)
/* Compatibility constant for the legacy 2D preview/tile-layer consumers.
 * The native document and 3D authoring inventory grow with checked allocation. */
#define HENKA_SCENE_DOCUMENT_MAX_OBJECTS 1024U
#define HENKA_SCENE_DOCUMENT_MAX_BEHAVIORS_PER_OBJECT 8U
#define HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES 128U
#define HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES 512U
#define HENKA_SCENE_DOCUMENT_MAX_PROMPT_BYTES 128U
#define HENKA_SCENE_DOCUMENT_MAX_FILE_BYTES (4U * 1024U * 1024U)
#define HENKA_SCENE_DOCUMENT_MAX_INSPECTION_BYTES (128U * 1024U)
#define HENKA_SCENE_DOCUMENT_DEFAULT_NAME "Untitled Scene"

typedef struct henka_scene_document henka_scene_document;
typedef uint64_t henka_scene_document_id;

#define HENKA_INVALID_SCENE_DOCUMENT_ID ((henka_scene_document_id)0)

typedef enum henka_scene_document_source_kind
{
    HENKA_SCENE_DOCUMENT_SOURCE_NONE = 0,
    HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE,
    HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH,
    HENKA_SCENE_DOCUMENT_SOURCE_ASSET
} henka_scene_document_source_kind;

typedef enum henka_scene_document_primitive_kind
{
    HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX = 0,
    HENKA_SCENE_DOCUMENT_PRIMITIVE_SPHERE,
    HENKA_SCENE_DOCUMENT_PRIMITIVE_PLANE
} henka_scene_document_primitive_kind;

typedef enum henka_scene_document_asset_kind
{
    HENKA_SCENE_DOCUMENT_ASSET_UNKNOWN = 0,
    HENKA_SCENE_DOCUMENT_ASSET_MESH,
    HENKA_SCENE_DOCUMENT_ASSET_GLTF_SCENE,
    HENKA_SCENE_DOCUMENT_ASSET_MATERIAL,
    HENKA_SCENE_DOCUMENT_ASSET_PREFAB
} henka_scene_document_asset_kind;

typedef struct henka_scene_document_source
{
    henka_scene_document_source_kind kind;
    henka_scene_document_primitive_kind primitive;
    henka_vec3 primitive_dimensions;
    henka_scene_document_asset_kind asset_kind;
    char path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    /* Optional editor-owned metadata accompanying a native HAMS source.
     * Geometry remains authoritative in path; this distinct confined
     * reference carries versioned authoring state, not runtime geometry. */
    char native_metadata_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    /* Prefab instance provenance is value-owned Scene Document state. The
     * root ID identifies one placed instance in this document; the source ID
     * and source revision identify the corresponding reusable prefab entry and
     * snapshot. These fields are zero for every non-prefab source. */
    henka_scene_document_id prefab_instance_root_id;
    uint64_t prefab_source_id;
    uint64_t prefab_source_revision;
    /* A non-root prefab member may persist an explicit local transform
     * override. The root placement remains object.transform. When false,
     * prefab_local_transform is ignored and defaults to identity. */
    bool prefab_local_transform_override;
    henka_transform prefab_local_transform;
} henka_scene_document_source;

#define HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID UINT64_C(0)

/* Supported non-terrain texture dependency identities may be persisted by
 * confined source path when a manager-owned material instance explicitly
 * overrides them. Texture pointers, shaders, manager-owned material
 * definitions, and terrain-layer resources remain outside Scene Document
 * authority. */
#define HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR (UINT32_C(1) << 0U)
#define HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_NORMAL (UINT32_C(1) << 1U)
#define HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_METALLIC_ROUGHNESS (UINT32_C(1) << 2U)
#define HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_OCCLUSION (UINT32_C(1) << 3U)
#define HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_EMISSIVE (UINT32_C(1) << 4U)
#define HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_TRANSMISSION (UINT32_C(1) << 5U)
#define HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_THICKNESS (UINT32_C(1) << 6U)
#define HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_KNOWN_MASK UINT32_C(0x7F)

typedef struct henka_scene_document_renderer
{
    bool enabled;
    char material_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    bool material_override;
    henka_material_type material_type;
    int base_color_uv_set;
    int normal_uv_set;
    int metallic_roughness_uv_set;
    int occlusion_uv_set;
    int emissive_uv_set;
    int transmission_uv_set;
    int thickness_uv_set;
    henka_vec4 base_color;
    float metallic;
    float roughness;
    henka_vec3 emissive;
    float emissive_strength;
    float specular_factor;
    henka_vec3 specular_color;
    float ior;
    float transmission;
    float thickness;
    float attenuation_distance;
    henka_vec3 attenuation_color;
    float subsurface;
    henka_vec3 subsurface_color;
    float normal_scale;
    float occlusion_strength;
    float clearcoat;
    float clearcoat_roughness;
    float alpha_cutoff;
    henka_material_alpha_mode alpha_mode;
    bool use_texture;
    bool use_lighting;
    bool depth_test;
    bool double_sided;
    bool cast_shadows;
    bool receive_shadows;
    uint32_t texture_override_mask;
    /* Indexed by texture override bit position. Absent slots use default color. */
    uint32_t texture_descriptor_mask;
    henka_texture_descriptor texture_descriptors[7];
    char base_color_texture_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char normal_texture_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char metallic_roughness_texture_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char occlusion_texture_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char emissive_texture_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char transmission_texture_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char thickness_texture_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_vec3 sheen_color;
    float sheen_roughness;
} henka_scene_document_renderer;

/* Project the authored renderer scalar/UV/flag values onto an existing
 * material without replacing borrowed shader, textures, names or terrain
 * resources. This is a value mapping, not resource publication: callers
 * subsequently validate the completed material through its own authority. */
henka_result henka_scene_document_overlay_material_values(
    const henka_scene_document_renderer* renderer,henka_material* in_out_material);

/* Borrowed authored path for one recognized texture override bit;
 * NULL for an invalid bit or renderer. Empty means an explicit clear
 * when the corresponding mask bit is set. */
const char* henka_scene_document_renderer_texture_path(
    const henka_scene_document_renderer* renderer, uint32_t bit);

typedef struct henka_scene_document_interaction
{
    bool enabled;
    float max_distance;
    char prompt[HENKA_SCENE_DOCUMENT_MAX_PROMPT_BYTES];
    /* Explicit pinned direct parent; zero is ordinary nearest-hit behavior. */
    henka_scene_document_id proxy_parent_id;
} henka_scene_document_interaction;

/* One-way authored gameplay opening, activated by the ordinary interaction
 * on a root solid kinematic centered OBB. Local pivot is scaled with the
 * object; rotation is a signed axis-angle vector in local axes, radians.
 * Positive duration uses the native Play fixed tick. Disabled is all zero. */
typedef struct henka_scene_document_hinged_door
{
    bool enabled;
    henka_vec3 hinge_local;
    henka_vec3 rotation_local;
    uint32_t duration_ticks;
} henka_scene_document_hinged_door;

typedef struct henka_scene_document_physics
{
    bool enabled;
    henka_physics_body_type body_type;
    henka_physics_shape_type shape;
    /* World-space offset from the body transform position, as in the
     * runtime collider descriptor. An oriented box rotates about its
     * collider center; this offset does not rotate with the object. */
    henka_vec3 collider_offset;
    float sphere_radius;
    float capsule_radius;
    float capsule_half_height;
    henka_vec3 box_half_extents;
    bool is_trigger;
    float mass;
    henka_physics_material material;
    uint32_t layer;
    uint32_t mask;
} henka_scene_document_physics;

/* Value-owned controller authoring. The runtime controller creates and owns
 * its physics body during Play; the document stores only validated settings.
 * The component is mutually exclusive with an authored physics body. */
typedef struct henka_scene_document_character_controller
{
    bool enabled;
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
} henka_scene_document_character_controller;

typedef uint64_t henka_scene_document_behavior_id;

#define HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID ((henka_scene_document_behavior_id)0)

typedef struct henka_scene_document_behavior
{
    henka_scene_document_behavior_id id;
    bool enabled;
    henka_script_language language;
    char asset_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
} henka_scene_document_behavior;

typedef struct henka_scene_document_sprite2d
{
    bool enabled;
    char atlas_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_texture_descriptor descriptor;
    henka_sprite2d_region region;
    henka_vec4 tint;
    int32_t layer, order;
} henka_scene_document_sprite2d;

/* An H2TM layer remains an independent tile-cell asset. The Scene Document
 * owns its placement, visibility, atlas identity and ordering. Root-only
 * axis-aligned planar transforms: XY position is grid origin, positive XY
 * scale is cell size, Z is depth. Exact authored atlas dimensions prevent
 * silent tile-ID remapping on an incompatible atlas replacement. */
typedef struct henka_scene_document_tilemap2d
{
    bool enabled;
    char layer_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char atlas_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    uint32_t texture_width, texture_height, tile_width, tile_height;
    int32_t layer, order;
    /* Optional H2TS collision and terrain metadata, empty for plain atlas. */
    char tileset_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
} henka_scene_document_tilemap2d;

/* Explicit player binding for a root sprite. Optional HAG2 graph uses
 * 1-based row-major uniform atlas cells of the authored sprite's size.
 * Authored controller half extents are world units, not sprite pixels.
 * Camera following is optional; runtime cursor/velocity are never saved. */
typedef struct henka_scene_document_player2d
{
    bool enabled;
    henka_controller2d_config controller;
    bool follow_camera;
    char animation_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    uint64_t initial_state;
    bool camera_profile_enabled;
    henka_camera2d_profile camera_profile;
    /* Initial H2PW asset: body/joint IDs refer to document objects. Scene
     * transforms override asset poses. Nonzero layer opts into coupling. */
    char physics_world_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    uint32_t collision_layer;
    float collision_friction;
} henka_scene_document_player2d;

typedef struct henka_scene_document_controller2d
{
    bool enabled;
    henka_controller2d_config config;
    uint32_t collision_layer;
    float collision_friction;
} henka_scene_document_controller2d;

/* Explicit static 2D lighting object. Ambient defines the receiver layer
 * range; point and blocker positions come from the root object transform.
 * Blocker half extents are world units. No 3D light conversion is implied. */
typedef enum henka_scene_document_light2d_kind {
    HENKA_DOCUMENT_LIGHT2D_NONE=0,HENKA_DOCUMENT_LIGHT2D_AMBIENT,
    HENKA_DOCUMENT_LIGHT2D_POINT,HENKA_DOCUMENT_LIGHT2D_OCCLUDER
} henka_scene_document_light2d_kind;
typedef struct henka_scene_document_light2d {
    henka_scene_document_light2d_kind kind;
    henka_vec3 color;
    float radius,intensity;
    int32_t minimum_layer,maximum_layer;
    uint32_t mask;
    henka_vec2 half;
} henka_scene_document_light2d;

typedef enum henka_particle2d_activation {
    HENKA_PARTICLE2D_AUTOSTART=0,HENKA_PARTICLE2D_TRIGGER_BEGIN,HENKA_PARTICLE2D_GRAPH_ENTRY
} henka_particle2d_activation;

/* Pure authoring data. It contains no renderer pointers, asset-manager
 * ownership, physics body IDs, runtime scene handles, or UI state. */
typedef struct henka_scene_document_object
{
    henka_scene_document_id id;
    char name[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    bool visible;
    henka_transform transform;
    henka_scene_document_source source;
    henka_scene_document_renderer renderer;
    henka_scene_document_interaction interaction;
    henka_scene_document_hinged_door hinged_door;
    henka_scene_document_physics physics;
    henka_scene_document_character_controller character_controller;
    henka_audio_emitter_config audio;
    size_t behavior_count;
    henka_scene_document_behavior behaviors[HENKA_SCENE_DOCUMENT_MAX_BEHAVIORS_PER_OBJECT];
    henka_scene_document_id parent_id;
    henka_scene_document_sprite2d sprite2d;
    henka_scene_document_tilemap2d tilemap2d;
    henka_scene_document_player2d player2d;
    /* Render-only parallax on an authored root sprite. A factor of one
     * preserves world motion; zero anchors that axis to the camera origin.
     * Never changes canonical pose, collision or authoring history. */
    bool parallax2d_enabled;
    henka_vec2 parallax2d_factor;
    bool parallax2d_repeat_x, parallax2d_repeat_y;
    henka_scene_document_light2d light2d;
    /* A stationary root sprite becomes the particle appearance template;
     * the original is not drawn during particle presentation. */
    bool particle2d_enabled;
    henka_particle2d_config particle2d;
    /* Event-driven finite emitters restart on a matching committed event.
     * A zero binding matches any tile layer or entered graph state. */
    henka_particle2d_activation particle2d_activation;
    uint64_t particle2d_event_id;
    /* Independent passive animation of a non-player sprite. HAG2 states
     * and atlas-cell numbering are identical to the player binding. */
    bool animation2d_enabled;
    char animation2d_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    uint64_t animation2d_initial_state;
    uint32_t animation2d_flags;
    henka_scene_document_controller2d controller2d;
} henka_scene_document_object;
/* Structural eligibility for static source-triangle physics. The native
 * project owner must additionally validate any metadata as canonical
 * material-only, plus geometry, regular-file confinement and collider limits. */
bool henka_scene_document_native_triangle_collider_eligible(
    const henka_scene_document_object* object);


henka_scene_document_object henka_scene_document_object_default(void);
/* Project authored sprite values to a caller-resolved atlas identity. */
henka_result henka_scene_document_sprite2d_component(const henka_scene_document_object* object,
    uint64_t texture_key, henka_scene_sprite2d* out_sprite);
henka_scene_document_behavior henka_scene_document_behavior_default(void);
henka_scene_document_character_controller
henka_scene_document_character_controller_default(void);

henka_result henka_scene_document_create(henka_scene_document** out_document);
void henka_scene_document_destroy(henka_scene_document* document);
henka_result henka_scene_document_clear(henka_scene_document* document);
/* Scene identity is document metadata, distinct from every entity name. */
henka_result henka_scene_document_get_name(
    const henka_scene_document* document,
    char* out_name,
    size_t out_capacity);
henka_result henka_scene_document_set_name(
    henka_scene_document* document,
    const char* name);
/* Replaces destination with a validated authored snapshot transactionally.
 * Persistent object/behavior IDs and the allocation watermark are copied
 * exactly; runtime pointers and handles are not part of the document. */
henka_result henka_scene_document_copy(
    henka_scene_document* destination,
    const henka_scene_document* source);
/* Swaps validated fixed-storage contents without allocating. The document
 * objects remain at their original addresses so borrowed bridge pointers stay
 * valid; the prepared source owns the previous destination contents after
 * the swap. */
henka_result henka_scene_document_swap_contents(
    henka_scene_document* destination,
    henka_scene_document* prepared_source);
/* Compares the complete persisted scene-document authority using the same
 * canonical encoding as save/load. Runtime handles and struct padding are
 * intentionally excluded. */
henka_result henka_scene_document_content_equal(
    const henka_scene_document* left,
    const henka_scene_document* right,
    bool* out_equal);
size_t henka_scene_document_get_object_count(const henka_scene_document* document);
/* Preflight owned storage only; no object, identity or serialized content changes. */
henka_result henka_scene_document_reserve_object_capacity(henka_scene_document* document,size_t capacity);
/* Compact read-only projection for hierarchy and interaction-proxy validation.
 * Copying complete document objects (including behavior and material payloads)
 * is unnecessary in those paths, particularly on bounded worker stacks.
 * These functions preserve the output on invalid index or ID. */
typedef struct henka_scene_document_link_info
{
    henka_scene_document_id id;
    henka_scene_document_id parent_id;
    henka_scene_document_id interaction_proxy_parent_id;
    bool interaction_enabled;
    bool has_2d_presentation;
} henka_scene_document_link_info;
henka_result henka_scene_document_get_link_info_at(
    const henka_scene_document* document,size_t index,
    henka_scene_document_link_info* out_info);
henka_result henka_scene_document_get_link_info(
    const henka_scene_document* document,henka_scene_document_id id,
    henka_scene_document_link_info* out_info);

henka_result henka_scene_document_get_object_at(
    const henka_scene_document* document,
    size_t index,
    henka_scene_document_object* out_object);
henka_result henka_scene_document_get_object(
    const henka_scene_document* document,
    henka_scene_document_id id,
    henka_scene_document_object* out_object);
henka_result henka_scene_document_add_object(
    henka_scene_document* document,
    const henka_scene_document_object* object,
    henka_scene_document_id* out_id);
henka_result henka_scene_document_duplicate_object(
    henka_scene_document* document,
    henka_scene_document_id source_id,
    henka_scene_document_id* out_id);
henka_result henka_scene_document_set_object(
    henka_scene_document* document,
    const henka_scene_document_object* object);
henka_result henka_scene_document_remove_object(
    henka_scene_document* document,
    henka_scene_document_id id);
/* The authored listener is value-only scene configuration. It is validated
 * and copied transactionally; runtime audio systems receive a separate
 * listener value when the scene is played. Legacy documents load with the
 * default listener. */
henka_result henka_scene_document_set_audio_listener(
    henka_scene_document* document,
    henka_audio_listener listener);
henka_result henka_scene_document_get_audio_listener(
    const henka_scene_document* document,
    henka_audio_listener* out_listener);
/* The authored environment stores only value-owned scene settings. HDR
 * textures remain borrowed runtime resources and are rejected by the setter
 * until a supported asset-path authority can reconstruct them. The getter
 * returns a runtime-compatible descriptor with hdr_texture set to NULL. Legacy
 * documents load with the default environment. */
henka_result henka_scene_document_set_environment(
    henka_scene_document* document,
    henka_scene_environment_desc environment);
henka_result henka_scene_document_get_environment(
    const henka_scene_document* document,
    henka_scene_environment_desc* out_environment);
/* Authored initial precipitation. Older documents default to zero; runtime
 * advancement is not a document write. Invalid values are non-mutating. */
henka_result henka_scene_document_set_precipitation(henka_scene_document* document,
    henka_scene_precipitation_desc precipitation);
henka_result henka_scene_document_get_precipitation(const henka_scene_document* document,
    henka_scene_precipitation_desc* out_precipitation);
/* Optional project-relative HWTK initial sample. Bind loads and samples
 * the saved asset at an admitted tick, replacing only authored weather and
 * the reference, with no implicit clock. Empty path unbinds and keeps weather.
 * Bound saves/loads require the exact initial weather sample and paused
 * procedural sky; missing, changed-at-that-tick or invalid assets fail closed. */
typedef struct henka_scene_document_weather_binding {
    char relative_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    uint64_t initial_tick;
} henka_scene_document_weather_binding;
henka_result henka_scene_document_bind_weather(henka_scene_document* document,
    const char* project_root,const char* relative_path,uint64_t tick);
henka_result henka_scene_document_get_weather_binding(const henka_scene_document* document,
    henka_scene_document_weather_binding* out_binding);
/* Read a session-owned HWTK snapshot using the same dependency/initial
 * sample verification as HSCN save/load. No binding or invalid dependency
 * rejects without touching output. No implicit scene mutation. */
henka_result henka_scene_document_load_bound_weather_track(const henka_scene_document* document,
    const char* project_root,henka_weather_track* out_track);


/* The authored render settings contain direct lighting and fog values.
 * Value-owned local lights and probe volumes are stored separately; renderer
 * owned textures, shaders, and captured probe resources are not serialized.
 * Legacy documents load default local-light and probe configuration. */
henka_result henka_scene_document_set_render_settings(
    henka_scene_document* document,
    henka_scene_render_settings settings);
henka_result henka_scene_document_get_render_settings(
    const henka_scene_document* document,
    henka_scene_render_settings* out_settings);
/* Local lights and reflection-probe volumes are value-owned authored scene
 * configuration. Renderer-owned captured textures are derived after load and
 * are not serialized as document state. */
/* v28 remains the exact wire format for scenes with no extension.
 * v29 carries a sorted sparse extension. Legacy resource setters affect
 * only the first four slots and reflection probes. */
henka_result henka_scene_document_get_extended_lights(const henka_scene_document* document,
    const henka_scene_light_entry** out_entries,size_t* out_count);
henka_result henka_scene_document_set_extended_lights(henka_scene_document* document,
    const henka_scene_light_entry* entries,size_t count);
henka_result henka_scene_document_add_light(henka_scene_document* document,
    henka_scene_light_desc light,uint32_t* out_index);
henka_result henka_scene_document_get_light(const henka_scene_document* document,
    uint32_t index,henka_scene_light_desc* out);
henka_result henka_scene_document_update_light(henka_scene_document* document,
    uint32_t index,henka_scene_light_desc light);
henka_result henka_scene_document_remove_light(henka_scene_document* document,uint32_t index);
henka_result henka_scene_document_set_render_resources(
    henka_scene_document* document,
    henka_scene_render_resources resources);
henka_result henka_scene_document_get_render_resources(
    const henka_scene_document* document,
    henka_scene_render_resources* out_resources);
/* An authored scene camera is optional. Legacy documents have no authored
 * camera; callers can choose whether to retain or replace their runtime
 * camera when applying a document. */
henka_result henka_scene_document_set_camera(
    henka_scene_document* document,
    const henka_camera* camera);
henka_result henka_scene_document_clear_camera(
    henka_scene_document* document);
bool henka_scene_document_has_camera(
    const henka_scene_document* document);
henka_result henka_scene_document_get_camera(
    const henka_scene_document* document,
    henka_camera* out_camera);
size_t henka_scene_document_get_behavior_count(
    const henka_scene_document* document,
    henka_scene_document_id object_id);
henka_result henka_scene_document_get_behavior_at(
    const henka_scene_document* document,
    henka_scene_document_id object_id,
    size_t index,
    henka_scene_document_behavior* out_behavior);
henka_result henka_scene_document_get_behavior(
    const henka_scene_document* document,
    henka_scene_document_id object_id,
    henka_scene_document_behavior_id behavior_id,
    henka_scene_document_behavior* out_behavior);
henka_result henka_scene_document_add_behavior(
    henka_scene_document* document,
    henka_scene_document_id object_id,
    const henka_scene_document_behavior* behavior,
    henka_scene_document_behavior_id* out_behavior_id);
henka_result henka_scene_document_set_behavior(
    henka_scene_document* document,
    henka_scene_document_id object_id,
    const henka_scene_document_behavior* behavior);
henka_result henka_scene_document_remove_behavior(
    henka_scene_document* document,
    henka_scene_document_id object_id,
    henka_scene_document_behavior_id behavior_id);
henka_result henka_scene_document_validate(const henka_scene_document* document);

/* project_root is trusted by the caller; relative_path is always confined
 * beneath it. Saves use exclusive sibling temporary creation and atomic
 * replacement; existing temporary files are not modified or removed. Loads
 * replace the document only after a complete candidate has passed validation. */
henka_result henka_scene_document_save_file(
    const henka_scene_document* document,
    const char* project_root,
    const char* relative_path);
henka_result henka_scene_document_load_file(
    henka_scene_document* document,
    const char* project_root,
    const char* relative_path);

/* Produces a bounded, runtime-independent inspection report containing the
 * format, object IDs, source kinds, and component presence. */
henka_result henka_scene_document_format_inspection(
    const henka_scene_document* document,
    char* buffer,
    size_t buffer_capacity,
    size_t* out_size);

#endif

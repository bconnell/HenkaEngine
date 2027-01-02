#ifndef HENKA_ASSETS_H
#define HENKA_ASSETS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/result.h>
#include <henka/audio.h>
#include <henka/scene.h>
#include <henka/shader.h>
#include <henka/texture.h>
#include <henka/persistence.h>

typedef struct henka_asset_manager henka_asset_manager;
typedef struct henka_engine henka_engine;
typedef struct henka_mesh henka_mesh;
typedef struct henka_shader henka_shader;
typedef struct henka_texture henka_texture;
typedef struct henka_material_asset henka_material_asset;
typedef struct henka_gltf_scene_asset henka_gltf_scene_asset;
typedef struct henka_prefab henka_prefab;

#define HENKA_MATERIAL_MAX_FILE_BYTES ((size_t)65536U)

typedef enum henka_asset_type
{
    HENKA_ASSET_TYPE_UNKNOWN = 0,
    HENKA_ASSET_TYPE_SHADER,
    HENKA_ASSET_TYPE_TEXTURE,
    HENKA_ASSET_TYPE_MESH,
    HENKA_ASSET_TYPE_MATERIAL,
    HENKA_ASSET_TYPE_GLTF_SCENE,
    HENKA_ASSET_TYPE_AUDIO,
    HENKA_ASSET_TYPE_PREFAB
} henka_asset_type;

typedef struct henka_asset_metadata
{
    henka_asset_type type;
    const char* source_path;
    const char* display_name;
    bool loaded;
    bool fallback;
    bool reload_supported;
    const char* summary;
    const char* error_summary;
    bool has_texture_descriptor;
    henka_texture_descriptor texture_descriptor;
    /* Borrowed trusted root for a scoped file texture; NULL for legacy engine assets. */
    const char* source_root;
} henka_asset_metadata;

typedef enum henka_texture_residency_progression_mode
{
    HENKA_TEXTURE_RESIDENCY_PROGRESS_SYNCHRONOUS_MAIN_THREAD = 0,
    /* File reads occur on the bounded residency worker; validation and GPU
     * replacement remain owned by the main/render thread. Windows enables
     * this mode; other platforms retain the synchronous mode. */
    HENKA_TEXTURE_RESIDENCY_PROGRESS_ASYNCHRONOUS_IO
} henka_texture_residency_progression_mode;

typedef struct henka_texture_residency_diagnostics
{
    uint64_t budget_bytes;
    uint64_t resident_bytes;
    uint64_t uploaded_bytes;
    uint64_t evicted_bytes;
    uint64_t trimmed_bytes;
    uint64_t demoted_bytes;
    uint64_t failed_bytes;
    uint64_t source_failed_bytes;
    uint32_t budget_rejection_count;
    uint64_t unknown_failed_request_count;
    uint64_t unknown_source_failure_count;
    size_t managed_texture_count;
    size_t fallback_texture_count;
    size_t queued_request_count;
    uint64_t completed_request_count;
    uint64_t failed_request_count;
    uint64_t cancelled_request_count;
    uint64_t eviction_count;
    uint64_t eviction_failure_count;
    uint64_t trim_count;
    uint64_t trim_failure_count;
    uint64_t pinned_bytes;
    size_t pinned_texture_count;
    henka_texture_residency_progression_mode progression_mode;
    bool budget_exceeded;
} henka_texture_residency_diagnostics;

#define HENKA_MATERIAL_MAX_TEXTURE_DEPENDENCIES 19U

typedef enum henka_material_instance_parameter
{
    HENKA_MATERIAL_INSTANCE_METALLIC = 0,
    HENKA_MATERIAL_INSTANCE_ROUGHNESS,
    HENKA_MATERIAL_INSTANCE_SPECULAR_FACTOR,
    HENKA_MATERIAL_INSTANCE_IOR,
    HENKA_MATERIAL_INSTANCE_TRANSMISSION,
    HENKA_MATERIAL_INSTANCE_NORMAL_SCALE,
    HENKA_MATERIAL_INSTANCE_OCCLUSION_STRENGTH,
    HENKA_MATERIAL_INSTANCE_EMISSIVE_STRENGTH,
    HENKA_MATERIAL_INSTANCE_CLEARCOAT,
    HENKA_MATERIAL_INSTANCE_CLEARCOAT_ROUGHNESS,
    HENKA_MATERIAL_INSTANCE_ALPHA_CUTOFF,
    HENKA_MATERIAL_INSTANCE_SHEEN_ROUGHNESS,
    HENKA_MATERIAL_INSTANCE_BASE_COLOR,
    HENKA_MATERIAL_INSTANCE_EMISSIVE_COLOR,
    HENKA_MATERIAL_INSTANCE_SPECULAR_COLOR,
    HENKA_MATERIAL_INSTANCE_SHEEN_COLOR,
    HENKA_MATERIAL_INSTANCE_USE_LIGHTING,
    HENKA_MATERIAL_INSTANCE_DEPTH_TEST,
    HENKA_MATERIAL_INSTANCE_DOUBLE_SIDED,
    HENKA_MATERIAL_INSTANCE_CAST_SHADOWS,
    HENKA_MATERIAL_INSTANCE_RECEIVE_SHADOWS,
    HENKA_MATERIAL_INSTANCE_ALPHA_MODE,
    HENKA_MATERIAL_INSTANCE_THICKNESS,
    HENKA_MATERIAL_INSTANCE_ATTENUATION_DISTANCE,
    HENKA_MATERIAL_INSTANCE_ATTENUATION_COLOR,
    HENKA_MATERIAL_INSTANCE_BASE_COLOR_TEXTURE,
    HENKA_MATERIAL_INSTANCE_NORMAL_TEXTURE,
    HENKA_MATERIAL_INSTANCE_METALLIC_ROUGHNESS_TEXTURE,
    HENKA_MATERIAL_INSTANCE_OCCLUSION_TEXTURE,
    HENKA_MATERIAL_INSTANCE_EMISSIVE_TEXTURE,
    HENKA_MATERIAL_INSTANCE_SUBSURFACE,
    HENKA_MATERIAL_INSTANCE_SUBSURFACE_COLOR,
    /* Optional imported KHR_materials_transmission scalar texture override. */
    HENKA_MATERIAL_INSTANCE_TRANSMISSION_TEXTURE,
    /* Optional imported KHR_materials_volume thickness texture override. */
    HENKA_MATERIAL_INSTANCE_THICKNESS_TEXTURE,
    HENKA_MATERIAL_INSTANCE_PARAMETER_COUNT
} henka_material_instance_parameter;

typedef enum henka_material_texture_slot
{
    HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR = 0,
    HENKA_MATERIAL_TEXTURE_SLOT_NORMAL,
    HENKA_MATERIAL_TEXTURE_SLOT_METALLIC_ROUGHNESS,
    HENKA_MATERIAL_TEXTURE_SLOT_OCCLUSION,
    HENKA_MATERIAL_TEXTURE_SLOT_EMISSIVE,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_BASE_COLOR,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_NORMAL,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_METALLIC_ROUGHNESS,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_BASE_COLOR,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_NORMAL,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_METALLIC_ROUGHNESS,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_BASE_COLOR,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_NORMAL,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_METALLIC_ROUGHNESS,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER3_BASE_COLOR,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER3_NORMAL,
    HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER3_METALLIC_ROUGHNESS,
    HENKA_MATERIAL_TEXTURE_SLOT_THICKNESS,
    /* Imported KHR_materials_transmission scalar data. */
    HENKA_MATERIAL_TEXTURE_SLOT_TRANSMISSION
} henka_material_texture_slot;

typedef struct henka_material_dependency
{
    henka_material_texture_slot slot;
    henka_texture_usage usage;
    const henka_texture* texture;
} henka_material_dependency;

typedef struct henka_material_dependency_info
{
    uint64_t definition_revision;
    size_t dependency_count;
    henka_material_dependency dependencies[HENKA_MATERIAL_MAX_TEXTURE_DEPENDENCIES];
} henka_material_dependency_info;

/* A stack-owned effective material view. Texture and shader pointers remain
 * borrowed from the manager and the definition identity is not owned. */
typedef struct henka_material_instance
{
    const henka_material_asset* definition;
    henka_material material;
    uint64_t definition_revision;
    uint32_t override_mask;
    /* The original scalar/vector mask uses all 32 bits; texture overrides use
     * bit zero for transmission and bit one for thickness. */
    uint32_t texture_override_mask;
} henka_material_instance;

henka_asset_manager* henka_engine_get_asset_manager(henka_engine* engine);
const henka_asset_manager* henka_engine_get_asset_manager_const(const henka_engine* engine);

/*
 * Resolves a safe relative asset path beneath base_path. Rooted, UNC,
 * device, drive-qualified, traversal, and URI-like inputs are rejected.
 */
henka_result henka_assets_resolve_path(const char* base_path, const char* asset_path, char** out_path);
/* Shader loads require an initialized empty output slot. The returned shader
 * is borrowed and manager-owned; rejected or failed loads preserve a
 * non-empty caller slot and leave an empty slot empty. */
henka_result henka_assets_load_shader(
    henka_asset_manager* manager,
    const char* vertex_path,
    const char* fragment_path,
    henka_shader** out_shader);
henka_result henka_assets_load_shader_with_contract(
    henka_asset_manager* manager,
    const char* vertex_path,
    const char* fragment_path,
    const henka_shader_contract_desc* contract,
    henka_shader** out_shader);
/*
 * Assets returned by the manager are borrowed and remain owned by the manager.
 * Do not pass them to the public mesh, shader, or texture destroy functions.
 * Texture loads require an initialized empty output slot and preserve a
 * non-empty caller slot when rejected or failed. Equivalent confined path
 * spellings share one canonical cache identity. Windows identities are ASCII
 * case-insensitive while metadata preserves the normalized source spelling
 * first used to create the cache entry.
 */
henka_result henka_assets_load_texture(henka_asset_manager* manager, const char* path, henka_texture** out_texture);
henka_result henka_assets_load_texture_with_descriptor(
    henka_asset_manager* manager,
    const char* path,
    const henka_texture_descriptor* descriptor,
    henka_texture** out_texture);
/* Scoped identities include the caller-trusted stable root, relative source
 * and descriptor. Paths undergo confined regular-file preflight at each I/O;
 * callers must own the root and exclude concurrent path substitution.
 * Project resolution prefers present scoped files, retaining the legacy
 * engine-base namespace only for absent dependencies with no known
 * project source. A known source retains its root across descriptor changes.
 * Verified aliases of the same trusted directory share the texture owner;
 * distinct directories remain independent, even for identical filenames. */
henka_result henka_assets_load_texture_in_root(
    henka_asset_manager* manager,const char* root,const char* path,
    const henka_texture_descriptor* descriptor,henka_texture** out_texture);
henka_result henka_assets_load_project_texture(
    henka_asset_manager* manager,const char* root,const char* path,
    const henka_texture_descriptor* descriptor,henka_texture** out_texture);
/* Rejects a file-backed texture whose pointer cannot be reconstructed in
 * the supplied project namespace without silently switching its source. */
henka_result henka_assets_validate_project_texture_source(
    henka_asset_manager* manager,const char* root,const henka_texture* texture);
henka_result henka_assets_validate_project_material_texture_sources(
    henka_asset_manager* manager,const char* root,const henka_material* material);
henka_result henka_assets_reload_texture_in_root(
    henka_asset_manager* manager,const char* root,const char* path,
    const henka_texture_descriptor* descriptor,henka_texture** out_texture);
henka_result henka_assets_retry_failed_texture_in_root(
    henka_asset_manager* manager,const char* root,const char* path,
    const henka_texture_descriptor* descriptor,henka_texture** out_texture);
/* Reloads an existing manager-owned file-backed texture in place. The
 * descriptor-aware form selects the exact cache entry when one source path
 * has multiple semantic descriptors; the convenience form selects the
 * default color descriptor. A failed source, decode, upload, budget, or
 * revision-capacity check preserves the prior payload and metadata. */
henka_result henka_assets_reload_texture(
    henka_asset_manager* manager,
    const char* path,
    henka_texture** out_texture);
henka_result henka_assets_reload_texture_with_descriptor(
    henka_asset_manager* manager,
    const char* path,
    const henka_texture_descriptor* descriptor,
    henka_texture** out_texture);
/* Audio clips returned by the manager are borrowed and remain manager-owned.
 * Loads require an initialized empty output slot and preserve a non-empty
 * caller slot when rejected or failed. The cache identity is the same
 * confined, canonical project-relative path contract used by the other
 * file-backed asset types. */
henka_result henka_assets_load_audio_clip(
    henka_asset_manager* manager,
    const char* path,
    henka_audio_clip** out_clip);
/* Metadata-first streams for supported audio files are borrowed and
 * manager-owned. Loads require an initialized empty output slot and preserve
 * a non-empty caller slot when rejected or failed. Their canonical cache
 * identity is shared with resident clips for the same path, while the stream
 * remains a separate payload. */
henka_result henka_assets_load_audio_stream(
    henka_asset_manager* manager,
    const char* path,
    henka_audio_stream** out_stream);
/* Reloads an existing manager-owned resident audio clip in place. The
 * borrowed clip identity remains stable for emitters, and a failed source
 * read or format validation leaves both the prior payload and metadata live. */
henka_result henka_assets_reload_audio_clip(
    henka_asset_manager* manager,
    const char* path,
    henka_audio_clip** out_clip);
/* Reloads an existing manager-owned stream in place. Borrowed stream identity
 * remains stable for active voices; a failed source validation leaves the
 * prior decoder/file and metadata live. */
henka_result henka_assets_reload_audio_stream(
    henka_asset_manager* manager,
    const char* path,
    henka_audio_stream** out_stream);
/* Adopts one caller-created GPU texture under a stable confined runtime
 * identity. Ownership transfers only on success; the manager then owns the
 * borrowed texture pointer and destroys it with the other texture assets.
 * Runtime textures have no source-file reload path, so their metadata reports
 * reload_supported=false. Existing identities are rejected rather than
 * silently replacing a live dependency. Subsequent path loads of the runtime
 * identity return the adopted borrowed pointer as the identity authority. */
henka_result henka_assets_adopt_runtime_texture(
    henka_asset_manager* manager,
    const char* identity,
    henka_texture* texture,
    henka_texture** out_texture);
/* As above, with a manager-owned immutable copy of the caller's reconstruction
 * data. Borrowed recipe bytes remain valid for the lifetime of the manager.
 * The engine does not interpret these bytes as code or a filesystem path. */
henka_result henka_assets_adopt_runtime_texture_with_recipe(
    henka_asset_manager* manager, const char* identity, henka_texture* texture,
    const void* recipe, size_t bytes, henka_texture** out_texture);
henka_result henka_assets_get_runtime_texture_recipe(
    const henka_asset_manager* manager, const henka_texture* texture,
    const void** recipe, size_t* bytes);
/* A zero budget disables the limit. New loads and replacements that would
 * exceed a non-zero budget are rejected until the caller trims residency. */
henka_result henka_assets_set_texture_residency_budget(
    henka_asset_manager* manager,
    uint64_t budget_bytes);
henka_result henka_assets_get_texture_residency_diagnostics(
    const henka_asset_manager* manager,
    henka_texture_residency_diagnostics* out_diagnostics);
/* Selects bounded residency progression. Switching modes requires no queued
 * work and never changes a live texture payload. */
henka_result henka_assets_set_texture_residency_progression_mode(
    henka_asset_manager* manager,
    henka_texture_residency_progression_mode mode);
/* Starts the bounded active-frame residency scope. Pins made after this call
 * are retained until the next frame scope begins and are not trim candidates. */
henka_result henka_assets_begin_texture_residency_frame(
    henka_asset_manager* manager,
    uint64_t frame_index);
/* Ends the active residency scope immediately and releases all frame pins. */
henka_result henka_assets_end_texture_residency_frame(
    henka_asset_manager* manager);
/* Pins one manager-owned texture for the active residency frame. */
henka_result henka_assets_pin_texture_for_residency_frame(
    henka_asset_manager* manager,
    henka_texture* texture);
/* Coalesces a manager-owned KTX2 mip request. Repeated requests for
 * one texture retain the strongest resident-mip target. Processing is
 * explicit; asynchronous mode performs only bounded source reads away from
 * the render thread and commits GPU work during process calls. */
henka_result henka_assets_queue_texture_residency_request(
    henka_asset_manager* manager,
    henka_texture* texture,
    uint32_t resident_mip_count);
/* Queues a request with a deterministic priority. Higher priorities are
 * serviced first; equal priorities use mip demand and then request order.
 * Repeated references coalesce to the strongest mip target and priority.
 * The queue grows with checked allocation; failure preserves pending work. */
henka_result henka_assets_queue_texture_residency_request_with_priority(
    henka_asset_manager* manager,
    henka_texture* texture,
    uint32_t resident_mip_count,
    uint32_t priority);
henka_result henka_assets_process_texture_residency_requests(
    henka_asset_manager* manager,
    size_t max_requests,
    size_t* out_processed_requests);
/* Cancels all queued residency work, for example before replacing the active
 * scene. No GPU payload is touched; cancellation is cumulative diagnostics. */
henka_result henka_assets_cancel_texture_residency_requests(
    henka_asset_manager* manager,
    size_t* out_cancelled_requests);
/* Synchronously replaces a manager-owned KTX2 texture with a bounded prefix
 * of its mip chain. The source is reread transactionally; zero is not a
 * valid request, and non-KTX2 sources remain non-streamable. */
henka_result henka_assets_set_texture_resident_mips(
    henka_asset_manager* manager,
    henka_texture* texture,
    uint32_t resident_mip_count,
    henka_texture_info* out_info);
/* Synchronously trims the least-recently pinned eligible manager-owned KTX2
 * textures by demoting them to their smallest valid resident prefix until
 * target_bytes is met. Equal-use candidates prefer the larger texture. This
 * does not claim whole-resource eviction. A zero max_evictions means no
 * operation-count limit. Non-KTX2 sources are not candidates, and failure
 * leaves each texture's prior payload intact. */
henka_result henka_assets_trim_texture_residency(
    henka_asset_manager* manager,
    uint64_t target_bytes,
    size_t max_evictions,
    size_t* out_evicted_textures);
/* Applies the manager's configured non-zero budget using the same bounded,
 * transactional trim policy. A zero configured budget is a successful no-op. */
henka_result henka_assets_enforce_texture_residency_budget(
    henka_asset_manager* manager,
    size_t max_evictions,
    size_t* out_evicted_textures);
/* Services requests and budget trims using elapsed wall time instead of a
 * fixed request count. Each round attempts one request and one trim before
 * checking the deadline; individual transactions are not preemptible.
 * A positive finite budget is required. Unprocessed requests remain queued.
 * Call on the renderer-owning thread during an active residency frame.
 * Report counts are optional and reflect completed attempts, not GPU success. */
henka_result henka_assets_service_texture_residency(
    henka_asset_manager* manager,
    double work_budget_milliseconds,
    size_t* out_processed_requests,
    size_t* out_evicted_textures);
/* Mesh loads require an initialized empty output slot. The returned mesh is
 * borrowed and manager-owned. A cached source failure uses a path-specific
 * diagnostic mesh object rather than the manager's shared fallback object, so
 * the borrowed identity remains stable if a later retry recovers the source.
 * Rejected hard failures preserve a non-empty caller slot and leave an empty
 * slot empty. */
henka_result henka_assets_load_obj_mesh(henka_asset_manager* manager, const char* path, henka_mesh** out_mesh);
henka_result henka_assets_load_gltf_mesh(henka_asset_manager* manager, const char* path, henka_mesh** out_mesh);
/* Reimports a previously loaded manager-owned mesh transactionally. The
 * borrowed mesh identity remains stable, so live scene references continue to
 * point at the refreshed payload. A source or upload failure leaves the prior
 * mesh and metadata unchanged; cached fallback entries use the explicit retry
 * APIs below instead. */
henka_result henka_assets_reload_obj_mesh(
    henka_asset_manager* manager,
    const char* path,
    henka_mesh** out_mesh);
henka_result henka_assets_reload_gltf_mesh(
    henka_asset_manager* manager,
    const char* path,
    henka_mesh** out_mesh);
/* Composite glTF loads require an initialized empty mesh output slot. The
 * material value and mesh pointer are committed only after the complete load
 * succeeds; rejected or failed loads preserve both caller outputs. */
henka_result henka_assets_load_gltf_mesh_with_material(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* shader,
    henka_mesh** out_mesh,
    henka_material* out_material);
/* glTF material loads require an initialized empty output slot. The returned
 * asset is borrowed and manager-owned; rejected or failed loads preserve a
 * non-empty caller slot and leave an empty slot empty. */
henka_result henka_assets_load_gltf_material_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* shader,
    henka_material_asset** out_asset);
/* Resolves a previously loaded standalone material definition by its
 * canonical source identity. The returned definition is borrowed from the
 * manager and remains valid until that manager is destroyed. */
henka_result henka_assets_get_material_asset_for_path(
    const henka_asset_manager* manager,
    const char* path,
    const henka_material_asset** out_asset);
/* Returns metadata for a borrowed manager-owned material definition. The
 * source path is the stable identity that persistence may record without
 * copying the runtime definition into inline document state. */
henka_result henka_assets_get_material_metadata(
    const henka_asset_manager* manager,
    const henka_material_asset* asset,
    henka_asset_metadata* out_metadata);
/* Adopts a validated runtime material definition under a stable confined
 * identity. The manager owns the definition, name and identity; textures and
 * shader pointers remain borrowed manager-owned dependencies. Runtime
 * definitions have no source-file reload path and identity collisions are
 * rejected without changing the existing entry. The output slot must be empty;
 * rejected operations preserve a non-empty caller slot. */
henka_result henka_assets_adopt_runtime_material(
    henka_asset_manager* manager,
    const char* identity,
    const henka_material* material,
    henka_material_asset** out_asset);
/* The exact native .material schema as owned settings, for transactional
 * embedding in a scene checkpoint. Definitions must use durable texture
 * dependencies. The decode template supplies shader/name as for file load. */
henka_result henka_assets_encode_native_material_settings(
    henka_asset_manager* manager,const henka_material* material,henka_settings** out_settings);
henka_result henka_assets_decode_native_material_settings_in_root(
    henka_asset_manager* manager,const char* root,const henka_settings* settings,
    const henka_material* material_template,henka_material* out_material);
henka_result henka_assets_decode_native_material_settings(
    henka_asset_manager* manager,const henka_settings* settings,
    const henka_material* material_template,henka_material* out_material);
/* Saves a validated material to a .material file confined beneath root_path.
 * path is relative to that root. The file preserves the existing material
 * sidecar schema; shader and material name remain runtime authorities. Texture
 * dependencies must be manager-owned and have durable, reloadable source paths. */
henka_result henka_assets_save_native_material_file(
    henka_asset_manager* manager,
    const char* root_path,
    const char* path,
    const henka_material* material);
/* Loads a native .material file confined beneath root_path into the shared
 * manager-owned material cache. path is relative to that root. The template
 * supplies runtime-only material state, including the shader and name, which
 * are not serialized; file-backed properties and texture dependencies replace
 * their corresponding template values. The cached material borrows the
 * template's shader and name pointer; both must remain valid for the asset's
 * lifetime. Output must be empty; equivalent paths under the same root return
 * the same identity. */
/* Explicit opt-in to the engine's native material shader authority. Glass
 * uses the built-in material contract v3; ordinary native files use v1.
 * The existing template-taking loader never changes a supplied shader. */
henka_result henka_assets_load_builtin_native_material_template(
    henka_asset_manager* manager, henka_material_type type, henka_material* out_material);
bool henka_assets_is_builtin_neutral_thin_glass_shader(
    const henka_asset_manager* manager, const henka_shader* shader);
henka_result henka_assets_load_native_material_asset_builtin(
    henka_asset_manager* manager, const char* root_path, const char* path,
    henka_material_asset** out_asset);
henka_result henka_assets_load_native_material_asset(
    henka_asset_manager* manager,
    const char* root_path,
    const char* path,
    const henka_material* material_template,
    henka_material_asset** out_asset);
henka_result henka_assets_reload_native_material_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_material_asset** out_asset);
henka_result henka_assets_get_material_asset_material(
    const henka_material_asset* asset,
    henka_material* out_material);
henka_result henka_assets_get_material_asset_revision(
    const henka_material_asset* asset,
    uint64_t* out_revision);
henka_result henka_assets_get_material_asset_dependencies(
    const henka_material_asset* asset,
    henka_material_dependency_info* out_dependencies);
/* Reports the effective borrowed texture dependencies after instance
 * overrides. The definition revision remains available for refresh checks. */
henka_result henka_assets_get_material_instance_dependencies(
    const henka_material_instance* instance,
    henka_material_dependency_info* out_dependencies);
henka_result henka_assets_create_material_instance(
    const henka_material_asset* asset,
    henka_material_instance* out_instance);
/* Reconstruct editable differences from an existing scene's effective
 * material without resetting it to the shared definition. Unsupported
 * definition-only fields fail closed; the scene is never mutated. */
/* Rebuild exact instance override masks from a detached persisted effective
 * material and its immutable definition; reject unrepresentable differences. */
henka_result henka_assets_material_instance_from_effective(
    const henka_material_asset* asset, const henka_material* effective,
    henka_material_instance* out_instance);
henka_result henka_assets_capture_material_instance(
    const henka_scene* scene,henka_entity entity,henka_material_instance* out_instance);
henka_result henka_assets_refresh_material_instance(
    henka_material_instance* instance);
henka_result henka_assets_get_material_instance_material(
    const henka_material_instance* instance,
    henka_material* out_material);
/* Applies the validated effective instance view to a scene entity. The scene
 * receives its own material value; the definition and instance remain
 * caller-owned, so callers can refresh/reimport and apply again transactionally. */
henka_result henka_assets_apply_material_instance_to_entity(
    const henka_material_instance* instance,
    henka_scene* scene,
    henka_entity entity);
/* Refreshes scene entities that still use their manager-owned definition
 * directly after a transactional material or glTF-scene reload. Explicit
 * material-instance overrides are left untouched. */
henka_result henka_assets_refresh_scene_material_bindings(
    const henka_asset_manager* manager,
    henka_scene* scene,
    size_t* out_refreshed_count);
henka_result henka_assets_material_instance_set_float(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter,
    float value);
henka_result henka_assets_material_instance_set_vec3(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter,
    henka_vec3 value);
henka_result henka_assets_material_instance_set_vec4(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter,
    henka_vec4 value);
henka_result henka_assets_material_instance_set_bool(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter,
    bool value);
henka_result henka_assets_material_instance_set_alpha_mode(
    henka_material_instance* instance,
    henka_material_alpha_mode mode);
/* Assigns a borrowed semantic texture to an instance without changing the
 * shared definition. A null base-color texture disables texture sampling for
 * the effective instance; all other null values clear only that slot. The
 * imported transmission scalar and volume-thickness textures are also supported
 * instance slots. */
henka_result henka_assets_material_instance_set_texture(
    henka_material_instance* instance,
    henka_material_texture_slot slot,
    henka_texture* texture);
/* Clears one validated override or all overrides, restoring definition values
 * transactionally while preserving the stable definition identity. */
henka_result henka_assets_material_instance_reset_override(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter);
henka_result henka_assets_material_instance_reset_overrides(
    henka_material_instance* instance);
henka_result henka_assets_reload_gltf_material_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_material_asset** out_asset);
/* Reloads the manager-owned definition identified by the borrowed pointer.
 * Standalone glTF material assets reload through their material cache entry;
 * definitions embedded in a glTF scene reload through that scene's
 * transactional payload. Stable identity is preserved on success and the
 * prior definition remains live on failure. Revision exhaustion is a
 * fail-closed limit: the prior definition remains live and is not replaced. */
henka_result henka_assets_reload_material_asset(
    henka_asset_manager* manager,
    const henka_material_asset* asset,
    henka_material_asset** out_asset);
/* glTF scene loads require an initialized empty output slot. The returned scene
 * asset is borrowed and manager-owned; rejected or failed loads preserve a
 * non-empty caller slot and leave an empty slot empty. */
henka_result henka_assets_load_gltf_scene_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* shader,
    henka_gltf_scene_asset** out_asset);
henka_result henka_assets_reload_gltf_scene_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_gltf_scene_asset** out_asset);
/* Persisted prefab assets are loaded through the existing asset-manager
 * authority. The returned prefab is borrowed and remains manager-owned;
 * equivalent canonical paths return the same stable pointer. An inline
 * material shader is required only when the prefab contains inline material
 * values. */
henka_result henka_assets_load_prefab_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* inline_material_shader,
    henka_prefab** out_prefab);
/* Reloads an existing manager-owned prefab from its confined source path.
 * The borrowed prefab identity remains stable so existing instances continue
 * to reference the manager's authority. The candidate is fully loaded before
 * its contents are adopted; a failed read, validation, dependency, or path
 * check leaves the prior prefab, metadata, and caller output unchanged. */
henka_result henka_assets_reload_prefab_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* inline_material_shader,
    henka_prefab** out_prefab);
/* Instantiated entities borrow the scene asset's primitive mesh wrappers.
 * Successful reload preserves prior wrappers until the owning scene asset is
 * destroyed, so existing entities do not retain dangling mesh pointers. */
henka_result henka_assets_set_gltf_scene_active_scene(
    henka_gltf_scene_asset* asset,
    size_t scene_index);
/* Scene instantiation is transactional across imported entities, the active
 * camera, and local/global light state. A failed instantiation leaves the
 * target scene and its revision watermarks unchanged. */
henka_result henka_assets_instantiate_gltf_scene(
    henka_asset_manager* manager,
    const henka_gltf_scene_asset* asset,
    henka_scene* target_scene,
    const char* name_prefix,
    size_t* out_entity_count);

/*
 * Retries only a cached, reload-supported file-backed texture fallback from a
 * previous failed load. Embedded/runtime-only entries without an addressable
 * reload source are rejected. The descriptor-aware form selects the exact
 * cache entry when one source path has multiple semantic descriptors. The
 * convenience form selects the default color descriptor. The fallback entry
 * and borrowed texture pointer
 * remain intact when the replacement load fails. Failure leaves out_texture
 * null. Calling a retry on an entry that is no longer a fallback is rejected
 * and also leaves out_texture null. Success updates the existing borrowed
 * texture object in place, so materials do not retain a permanently stale
 * fallback pointer.
 */
henka_result henka_assets_retry_failed_texture(
    henka_asset_manager* manager,
    const char* path,
    henka_texture** out_texture);
henka_result henka_assets_retry_failed_texture_with_descriptor(
    henka_asset_manager* manager,
    const char* path,
    const henka_texture_descriptor* descriptor,
    henka_texture** out_texture);

/*
 * Retries only a cached source-failure fallback mesh entry. OBJ and glTF
 * fallback entries own path-specific diagnostic mesh objects. A failed retry
 * leaves that object and its metadata unchanged and leaves out_mesh null.
 * Calling a retry on an entry that is no longer a fallback is rejected and
 * also leaves out_mesh null. Success replaces the payload in place,
 * preserving the borrowed mesh pointer for scenes and other existing
 * consumers. Allocation and renderer failures
 * are not cached as successful recoveries.
 */
henka_result henka_assets_retry_failed_obj_mesh(henka_asset_manager* manager, const char* path, henka_mesh** out_mesh);
henka_result henka_assets_retry_failed_gltf_mesh(henka_asset_manager* manager, const char* path, henka_mesh** out_mesh);
const char* henka_assets_get_type_label(henka_asset_type type);
size_t henka_assets_get_metadata_count(const henka_asset_manager* manager);
/* Resolves the exact manager-owned texture represented by a metadata row.
 * Use the current row index; metadata indices may shift when assets are added. */
henka_result henka_assets_get_texture_at_metadata_index(
    const henka_asset_manager* manager,size_t index,henka_texture** out_texture);
henka_result henka_assets_get_metadata_at_index(const henka_asset_manager* manager, size_t index, henka_asset_metadata* out_metadata);
henka_result henka_assets_get_shader_metadata(const henka_asset_manager* manager, const henka_shader* shader, henka_asset_metadata* out_metadata);
/*
 * Path-specific fallback aliases support pointer metadata. The shared
 * manager error texture itself has no path-specific metadata.
 */
henka_result henka_assets_get_texture_metadata(const henka_asset_manager* manager, const henka_texture* texture, henka_asset_metadata* out_metadata);
henka_result henka_assets_get_mesh_metadata(const henka_asset_manager* manager, const henka_mesh* mesh, henka_asset_metadata* out_metadata);
henka_result henka_assets_get_audio_metadata(const henka_asset_manager* manager, const henka_audio_clip* clip, henka_asset_metadata* out_metadata);
henka_result henka_assets_get_audio_stream_metadata(
    const henka_asset_manager* manager,
    const henka_audio_stream* stream,
    henka_asset_metadata* out_metadata);
henka_result henka_assets_get_texture_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata);
henka_result henka_assets_get_mesh_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata);
henka_result henka_assets_get_audio_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata);
henka_result henka_assets_get_material_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata);
henka_result henka_assets_get_prefab_metadata(
    const henka_asset_manager* manager,
    const henka_prefab* prefab,
    henka_asset_metadata* out_metadata);
henka_result henka_assets_get_prefab_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata);
/* Borrowed manager-owned fallback assets. */
henka_texture* henka_assets_get_white_texture(henka_asset_manager* manager);
henka_texture* henka_assets_get_error_texture(henka_asset_manager* manager);
henka_mesh* henka_assets_get_fallback_mesh(henka_asset_manager* manager);

#endif

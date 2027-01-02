#ifndef SANDBOX3D_GAME_AUTHORING_H
#define SANDBOX3D_GAME_AUTHORING_H
#include <henka/authoring_module_join.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/dialogue.h>
#include <henka/persistence.h>
#include <henka/scene.h>
#include <henka/scene_document.h>

#include "project_path.h"
#include "project_save_transaction.h"
#include <henka/assets.h>
#include <henka/audio.h>
#include <henka/script.h>
#include <henka/script_source.h>

#include "play_session.h"
#include <henka/skeletal_player.h>

typedef struct sandbox3d_game_authoring sandbox3d_game_authoring;
typedef sandbox3d_play_input_query sandbox3d_game_authoring_input_query;

/* The coordinator owns authoring persistence, the dedicated Play world, and a
 * transactional runtime scene/bridge created for each Play session. */
henka_result sandbox3d_game_authoring_create(
    henka_scene* scene,
    const char* relative_path,
    sandbox3d_game_authoring** out_authoring);
/* Creates a coordinator for the normal in-place project-load path with the
 * owning engine's borrowed source authorities attached. The engine must
 * outlive the returned coordinator; generated meshes remain coordinator-owned
 * until destruction. */
henka_result sandbox3d_game_authoring_create_with_engine(
    henka_scene* scene,
    const char* relative_path,
    henka_engine* engine,
    sandbox3d_game_authoring** out_authoring);
/* Opens a project into freshly-created runtime/session state. The returned
 * scene is owned by the caller and is borrowed by the returned coordinator;
 * both outputs remain NULL unless manifest selection, document loading,
 * runtime entity binding, and bridge publication all succeed. */
henka_result sandbox3d_game_authoring_open_project(
    const char* project_root,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring);
/* Opens a project and materializes supported manager-owned mesh and prefab
 * sources into the fresh runtime scene. The asset manager is borrowed and
 * must outlive the returned scene and coordinator. Unsupported or
 * unresolvable sources fail closed before the candidate becomes observable. */
henka_result sandbox3d_game_authoring_open_project_with_assets(
    const char* project_root,
    henka_asset_manager* assets,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring);
/* Opens a project with the owning engine available for native primitive and
 * confined HAMS authoring-source reconstruction. Generated runtime meshes are
 * owned by the returned coordinator and remain valid until it is destroyed;
 * the coordinator still borrows the returned scene. Unsupported sources fail
 * closed. */
henka_result sandbox3d_game_authoring_open_project_with_engine(
    const char* project_root,
    henka_engine* engine,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring);
/* Stages a project startup-scene setting. The selected scene must already
 * exist and load successfully; the live scene and persisted manifest remain
 * unchanged until the coordinator is saved. */
henka_result sandbox3d_game_authoring_set_startup_scene(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* relative_path);
/* Validates a project-relative scene document without changing authoring or
 * project state. Used before destructive scene-transition confirmation. */
henka_result sandbox3d_game_authoring_validate_scene_document_path(
    const char* project_root,
    const char* relative_path);
henka_result sandbox3d_game_authoring_get_startup_scene(
    const sandbox3d_game_authoring* authoring,
    char* out_relative_path,
    size_t out_capacity);
/* Reads the persisted startup path without loading or changing live state. */
henka_result sandbox3d_game_authoring_peek_startup_scene(
    const sandbox3d_game_authoring* authoring,const char* project_root,
    char* out_relative_path,size_t out_capacity);

/* Stages a binding for one authored interaction target in the current startup
 * scene. NULL path removes, existing confined .hdlg path binds/rebinds.
 * No bytes are written until the existing scene/project Save transaction.
 * The returned path is borrowed until project settings change; NULL is unbound. */
henka_result sandbox3d_game_authoring_get_dialogue_binding(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id id,const char** out_path);
henka_result sandbox3d_game_authoring_set_dialogue_binding(
    sandbox3d_game_authoring* authoring,henka_scene_document_id id,const char* path);
/* Preflight destructive editor actions before they release a live entity.
 * Existing persisted bindings require staged removal and successful Save. */
bool sandbox3d_game_authoring_dialogue_protects_object(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id id);

bool sandbox3d_game_authoring_has_unsaved_project_settings(
    const sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_discard_project_settings(
    sandbox3d_game_authoring* authoring);
/* Opens one explicit project-relative scene into an isolated candidate. The
 * project startup-scene manifest is read only and remains unchanged. */
henka_result sandbox3d_game_authoring_open_scene(
    const char* project_root,
    const char* relative_path,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring);
/* Engine-backed Open Scene variant rematerializes supported persisted asset
 * sources before returning the isolated candidate scene and coordinator. */
henka_result sandbox3d_game_authoring_open_scene_with_engine(
    const char* project_root,
    const char* relative_path,
    henka_engine* engine,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring);
void sandbox3d_game_authoring_destroy(
    sandbox3d_game_authoring* authoring);

/* Registration is idempotent.  A missing live parent chain is registered
 * root-to-leaf transactionally before the requested entity. */
henka_result sandbox3d_game_authoring_register_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_id* out_document_id);
/* Creates a canonical source-less spatial Audio authoring point.  The
 * empty clip is disabled until the user chooses a valid project-relative
 * path; no render mesh, collision body or runtime voice is fabricated.
 * The live scene and document receive one ordinary entity or neither. */
henka_result sandbox3d_game_authoring_create_audio_emitter(
    sandbox3d_game_authoring* authoring, henka_transform transform,
    henka_entity* out_entity, henka_scene_document_id* out_document_id);
/* Registers a newly-created ordinary authored duplicate. Prefab instance
 * members are rejected until the coordinator has explicit instance-duplication
 * semantics, so a clone cannot silently lose its prefab provenance. */
henka_result sandbox3d_game_authoring_register_duplicate_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity source_entity,
    henka_entity duplicate_entity,
    henka_scene_document_id* out_document_id);
/* Captures one ordinary authored scene root into a confined prefab asset. The
 * source document and live scene are unchanged; prefab-instance members are
 * rejected until explicit instance-duplication semantics exist. */
henka_result sandbox3d_game_authoring_create_prefab_asset(
    sandbox3d_game_authoring* authoring,
    henka_entity root_entity,
    const char* project_root,
    const char* relative_path);
/* Rebuilds an existing manager-owned Prefab from one ordinary authored source
 * entity, persists the candidate, and refreshes every mapped instance in one
 * scene transaction. The bounded path rejects membership changes and Prefab
 * members as sources until the authoring document can reconcile those cases
 * without losing source-local identity. */
henka_result sandbox3d_game_authoring_update_prefab_asset_from_entity(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* asset_path,
    henka_entity source_entity);
/* Loads one manager-owned prefab asset and places a real mapped instance in
 * the authoring scene. The new members are registered in the Scene Document
 * with prefab provenance, so the placement remains save/load reconstructible.
 * The asset manager and its configured project root are borrowed authorities. */
henka_result sandbox3d_game_authoring_instantiate_prefab_asset(
    sandbox3d_game_authoring* authoring,
    const char* asset_path,
    henka_transform root_transform,
    henka_entity* out_root_entity);
henka_result sandbox3d_game_authoring_instantiate_prefab_asset_under_parent(
    sandbox3d_game_authoring* authoring,
    const char* asset_path,
    henka_entity parent_entity,
    henka_transform root_transform,
    henka_entity* out_root_entity);
/* Removes every mapped member of one authored prefab instance while retaining
 * the manager-owned prefab asset and all other scene instances. The supplied
 * entity may be any live member of the instance. */
henka_result sandbox3d_game_authoring_destroy_prefab_instance(
    sandbox3d_game_authoring* authoring,
    henka_entity instance_entity);
/* Deliberately removes Prefab ownership from one manager-owned authored
 * instance while retaining its live entities and persistent document IDs.
 * Current supported authored state and hierarchy are synchronized into a
 * prepared Scene Document candidate before Prefab provenance is removed.
 * Live meshes must be absent or resolve to a manager-owned reconstructible
 * mesh source; otherwise unpack fails before publication instead of silently
 * losing source identity. The supplied entity may be any live instance member. */
henka_result sandbox3d_game_authoring_unpack_prefab_instance(
    sandbox3d_game_authoring* authoring,
    henka_entity instance_entity);

/* Captures current supported live edits on one mapped Prefab member as
 * explicit instance-owned Scene Document state. Non-root local transform and
 * manager-owned asset-backed material overrides are supported. This operation
 * deliberately does not rewrite the reusable .hprefab source asset. It enters
 * the existing Game Authoring undo/redo history. */
henka_result sandbox3d_game_authoring_apply_prefab_instance_edits(
    sandbox3d_game_authoring* authoring,
    henka_entity instance_entity);

/* Restores supported instance-owned state on one mapped Prefab member to the
 * current Prefab source. The root transform remains instance placement;
 * non-root local transform and manager-owned asset-backed material overrides
 * are reverted. This operation enters the existing Game Authoring history. */
henka_result sandbox3d_game_authoring_revert_prefab_instance_edits(
    sandbox3d_game_authoring* authoring,
    henka_entity instance_entity);
/* Removes the binding and promotes direct children to authored roots, matching
 * the runtime scene's parent-destruction semantics.  Any still-live child is
 * detached from the runtime scene before its authored parent link is cleared. */
henka_result sandbox3d_game_authoring_unregister_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity);
henka_result sandbox3d_game_authoring_get_object_for_entity(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_id* out_document_id,
    henka_scene_document_object* out_object);
/* Looks up an ordinary, currently rendered canonical OBJ asset source.
 * A NULL out_relative_path performs the non-mutating eligibility check.
 * The returned path is a borrowed immutable asset-manager source identity. */
henka_result sandbox3d_game_authoring_get_editable_obj_source(
    const sandbox3d_game_authoring* authoring, henka_entity entity,
    const char** out_relative_path);
/* Resolves the same authorized source against the owning engine's asset base.
 * The caller owns the returned confined path and must free it with henka_free. */
henka_result sandbox3d_game_authoring_resolve_editable_obj_source(
    const sandbox3d_game_authoring* authoring, henka_entity entity,
    char** out_path);
/* Enumerates canonical authored records and their live generation-checked
 * entities in document order; editor-only runtime helpers are not records.
 * The object output is unchanged on error and entity is invalidated. */
henka_result sandbox3d_game_authoring_get_object_at(
    const sandbox3d_game_authoring* authoring,size_t index,
    henka_entity* out_entity,henka_scene_document_object* out_object);
size_t sandbox3d_game_authoring_get_object_count(
    const sandbox3d_game_authoring* authoring);
/* True only for an explicitly authored camera, not a runtime fallback. */
bool sandbox3d_game_authoring_has_authored_camera(const sandbox3d_game_authoring* authoring);
/* In an editor, the live camera's aspect follows the dock viewport. Preserve
 * an existing authored output aspect, or use this full-frame fallback for a
 * new/legacy scene. Zero-initialized coordinators retain native capture behavior. */
henka_result sandbox3d_game_authoring_set_editor_camera_aspect_fallback(
    sandbox3d_game_authoring* authoring, float full_frame_aspect);
/* Scene identity is canonical Scene Document metadata, separate from entity
 * names. Renames participate in the coordinator's bounded undo/redo history. */
henka_result sandbox3d_game_authoring_get_scene_name(
    const sandbox3d_game_authoring* authoring,
    char* out_name,
    size_t out_capacity);
henka_result sandbox3d_game_authoring_set_scene_name(
    sandbox3d_game_authoring* authoring,
    const char* name);
/* Resolves a persistent authored identity to its currently bound live entity.
 * The coordinator remains the sole owner of this mapping; callers do not
 * receive a raw document or bridge pointer. */
henka_result sandbox3d_game_authoring_get_entity_for_document_id(
    const sandbox3d_game_authoring* authoring,
    henka_scene_document_id document_id,
    henka_entity* out_entity);
/* Resolve only the currently published Play clone binding. */
henka_result sandbox3d_game_authoring_get_play_entity_for_document_id(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,henka_entity* out_entity);
/* Validate canonical nonphysical visual-only subtree. When require_play
 * is true, resolve the exact currently owned Play entity, never edit IDs. */
henka_result sandbox3d_game_authoring_resolve_visual_rig(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id root,bool require_play,henka_entity* out);
/* Bind a noninteractive direct child of the already validated visual rig.
 * Authored and live parent identities must agree; no guessed runtime IDs. */
henka_result sandbox3d_game_authoring_resolve_visual_rig_joint(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id root,
    henka_scene_document_id joint,bool require_play,henka_entity* out);

henka_result sandbox3d_game_authoring_update_object_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    const henka_scene_document_object* object);
/* Reparents through the canonical Scene Document and runtime bridge. The
 * requested mode is evaluated on a disposable clone first so invalid
 * parents, cycles, stale entities, and unsupported transform relationships
 * fail before authored or live state is changed. */
/* First active assembly slice: root movement goes through canonical hierarchy
 * closure, child source changes/detach require a later explicit transaction. */
bool sandbox3d_game_authoring_has_active_assemblies(const sandbox3d_game_authoring* a);
bool sandbox3d_game_authoring_is_assembly_root(const sandbox3d_game_authoring* a,henka_scene_document_id id);
bool sandbox3d_game_authoring_is_assembly_source(const sandbox3d_game_authoring* a,henka_scene_document_id id);
henka_result sandbox3d_game_authoring_translate_assembly_root(sandbox3d_game_authoring* a,
    henka_scene_document_id id,henka_vec3 position);
const henka_authoring_mesh* sandbox3d_game_authoring_get_assembly_root_mesh(
    const sandbox3d_game_authoring* a,henka_scene_document_id id);
henka_result sandbox3d_game_authoring_create_editor_assembly_body(
    const sandbox3d_game_authoring* a,henka_scene_document_id id,
    henka_physics_world* world,henka_physics_body_id* out_body);
/* Prepare a replacement coordinator/scene without publishing either live
 * scene or scene file. The caller stages editor native owners/physics and
 * publishes only after the renderer accepts the complete candidate. */
henka_result sandbox3d_game_authoring_prepare_assembly_join(
    sandbox3d_game_authoring* current,henka_engine* engine,
    henka_scene_document_id first,henka_scene_document_id second,
    unsigned int axis,float plane,const henka_authoring_module_region_map* regions,size_t region_count,
    henka_scene** out_scene,sandbox3d_game_authoring** out_authoring,henka_scene_document_id* out_root);
henka_result sandbox3d_game_authoring_prepare_assembly_join_auto(
    sandbox3d_game_authoring* current,henka_engine* engine,
    henka_scene_document_id first,henka_scene_document_id second,
    henka_scene** out_scene,sandbox3d_game_authoring** out_authoring,henka_scene_document_id* out_root);
bool sandbox3d_game_authoring_get_assembly_children(const sandbox3d_game_authoring* a,
    henka_scene_document_id root,henka_scene_document_id* first,henka_scene_document_id* second);
henka_result sandbox3d_game_authoring_prepare_assembly_detach(
    sandbox3d_game_authoring* current,henka_engine* engine,henka_scene_document_id root,
    henka_scene** out_scene,sandbox3d_game_authoring** out_authoring);
bool sandbox3d_game_authoring_history_is_assembly(const sandbox3d_game_authoring* a,bool undo);
henka_result sandbox3d_game_authoring_prepare_assembly_history(
    sandbox3d_game_authoring* current,henka_engine* engine,bool undo,
    henka_scene** out_scene,sandbox3d_game_authoring** out_authoring);
size_t sandbox3d_game_authoring_get_play_body_count(const sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_reparent_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity child,
    henka_entity parent,
    henka_scene_parenting_mode mode);
henka_result sandbox3d_game_authoring_unparent_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity child,
    henka_scene_parenting_mode mode);
/* Supported Game Authoring Scene Document object transactions use one bounded
 * history owner. Undo and redo restore the authored object and its live
 * entity; binding changes explicitly invalidate entries that may be stale. */
bool sandbox3d_game_authoring_can_undo(
    const sandbox3d_game_authoring* authoring);
bool sandbox3d_game_authoring_can_redo(
    const sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_undo(
    sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_redo(
    sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_set_play_input_context(
    sandbox3d_game_authoring* authoring,
    sandbox3d_game_authoring_input_query input_query,
    void* input_user_data,
    henka_vec3 observer_position);
/* A conditioned movement stick is copied with the admitted input context.
 * Non-finite or non-unit-disc input is rejected without changing context.
 * The legacy setter above supplies a neutral stick. */
henka_result sandbox3d_game_authoring_set_play_input_context_with_stick(
    sandbox3d_game_authoring* authoring,
    sandbox3d_game_authoring_input_query input_query,
    void* input_user_data,
    henka_vec3 observer_position, henka_vec2 movement_stick, bool gamepad_jump);
/* The audio system is borrowed and must outlive the authoring coordinator and
 * every Play session it starts. Enabled authored emitters fail closed when no
 * system is configured; Audio is never silently omitted from Play. */
henka_result sandbox3d_game_authoring_set_audio_system(
    sandbox3d_game_authoring* authoring,
    henka_audio_system* audio_system);
/* The asset manager is borrowed and must outlive the authoring coordinator
 * and every Play session it starts. */
henka_result sandbox3d_game_authoring_set_audio_asset_manager(
    sandbox3d_game_authoring* authoring,
    henka_asset_manager* asset_manager);
size_t sandbox3d_game_authoring_get_behavior_count_for_entity(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity);
henka_result sandbox3d_game_authoring_get_behavior_at_for_entity(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity,
    size_t index,
    henka_scene_document_behavior* out_behavior);
henka_result sandbox3d_game_authoring_get_behavior_for_entity(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_behavior_id behavior_id,
    henka_scene_document_behavior* out_behavior);
henka_result sandbox3d_game_authoring_add_behavior_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    const henka_scene_document_behavior* behavior,
    henka_scene_document_behavior_id* out_behavior_id);
henka_result sandbox3d_game_authoring_update_behavior_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    const henka_scene_document_behavior* behavior);
henka_result sandbox3d_game_authoring_remove_behavior_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_behavior_id behavior_id);
/* Reloads one persisted behavior in the isolated Play session. The authored
 * Scene Document is not mutated; candidate construction and generation-checked
 * runtime rebinding remain owned by the Play/script runtime layers. */
henka_result sandbox3d_game_authoring_reload_behavior_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_behavior_id behavior_id,
    henka_script_source_diagnostic* out_diagnostic);
/* Creates a confined template file and attaches its behavior transactionally.
 * The authoring coordinator owns the document mutation; project_root is only
 * borrowed for the duration of the call. */
henka_result sandbox3d_game_authoring_attach_script_template(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    henka_entity entity,
    henka_script_language language);

/* Snapshots and synchronizes every bound runtime object, camera, and scene
 * presentation setting into a validated document candidate before writing the
 * candidate and its bounded henka.project entry. The candidate is published
 * in memory only after both writes succeed. */
henka_result sandbox3d_game_authoring_save(
    sandbox3d_game_authoring* authoring,
    const char* project_root);
/* Saves the current authored document to a confined project-relative path.
 * Save As requires a new path; it does not replace another scene file. The
 * active path and project root change only after the scene and startup
 * manifest writes, plus the in-memory document publication, succeed. */
henka_result sandbox3d_game_authoring_save_as(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* relative_path);
/* Geometry-only extension of the ordinary Save/Save As path. The caller
 * supplies committed native source meshes (not preview or renderer meshes),
 * keyed by the same persistent document IDs. This is not sufficient to save
 * editor-only paint, modifier recipes, rigging or session history. */
henka_result sandbox3d_game_authoring_save_native_geometry(
    sandbox3d_game_authoring* authoring, const char* project_root,
    const sandbox3d_project_native_geometry* sources, size_t source_count);
henka_result sandbox3d_game_authoring_save_as_native_geometry(
    sandbox3d_game_authoring* authoring, const char* project_root,
    const char* relative_path,
    const sandbox3d_project_native_geometry* sources, size_t source_count);
/* Moves or renames an existing project scene without replacing another file.
 * If the moved scene is the active document, its save path follows the move;
 * if it is the persisted startup scene, the project setting follows it too. */
henka_result sandbox3d_game_authoring_move_scene(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path);
/* Copies the last saved version of a project scene to a new path without
 * changing the active document, its dirty state, or startup-scene settings. */
henka_result sandbox3d_game_authoring_duplicate_scene(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path);
/* Permanently removes one saved scene that is neither active nor referenced
 * by pending or persisted startup settings. The operation does not alter the
 * active document or project settings and is not undoable. */
henka_result sandbox3d_game_authoring_delete_scene(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* scene_relative_path,
    const sandbox3d_project_file_identity* expected_identity);
/* Reports whether the live scene differs from the last successfully saved or
 * loaded scene. The comparison uses the same live-state synchronization and
 * canonical document encoding as Save; an untitled scene is unsaved. */
henka_result sandbox3d_game_authoring_has_unsaved_changes(
    const sandbox3d_game_authoring* authoring,
    bool* out_has_unsaved_changes);
/* Loads the manifest-selected startup scene when henka.project is present;
 * an absent manifest falls back to the coordinator path. When the coordinator
 * was opened with an engine or asset manager, supported persisted mesh sources
 * are rematerialized into the candidate before publication. Malformed
 * manifests, unsafe paths, missing scenes, unsupported sources, or candidates
 * whose persistent object IDs do not exactly match the live bindings are
 * rejected before publication. */
henka_result sandbox3d_game_authoring_load(
    sandbox3d_game_authoring* authoring,
    const char* project_root);
/* Reloads the currently active scene path without re-resolving the startup
 * scene from the project manifest. */
henka_result sandbox3d_game_authoring_reload(
    sandbox3d_game_authoring* authoring,
    const char* project_root);
/* Extend the existing in-place reload transaction with an editor-owner
 * candidate. prepare may only modify the isolated scene and owned staging
 * state; discard runs on every failure after prepare is entered. publish
 * runs after both scene/document swaps, before old meshes retire. It may
 * reject only before mutating live external state; on rejection both swaps
 * are reversed and discard retires its candidate. */
typedef struct sandbox3d_game_authoring_reload_hooks
{
    void* user_data;
    henka_result (*prepare)(void*,const sandbox3d_game_authoring*,henka_scene*,const henka_scene_document*);
    henka_result (*publish)(void*,henka_scene*,henka_scene*);
    void (*discard)(void*);
    /* Optional: identify an old coordinator mesh still borrowed by a
     * non-replaced editor owner even when it is not the visible scene mesh. */
    bool (*retains_mesh)(void*,const henka_mesh*);
} sandbox3d_game_authoring_reload_hooks;
henka_result sandbox3d_game_authoring_reload_with_hooks(
    sandbox3d_game_authoring* authoring,const char* project_root,
    const sandbox3d_game_authoring_reload_hooks* hooks);
henka_result sandbox3d_game_authoring_save_play_state(
    sandbox3d_game_authoring* authoring,
    const char* project_root);
henka_result sandbox3d_game_authoring_load_play_state(
    sandbox3d_game_authoring* authoring,
    const char* project_root);
/* Standalone restart checkpoint seams: load only before first Play;
 * save only the retained runtime State after a verified successful Stop.
 * The caller owns the user directory, slot lock and explicit save policy. */
henka_result sandbox3d_game_authoring_load_restart_checkpoint(
    sandbox3d_game_authoring* authoring,const char* user_root,const char* slot,
    const char* project_id,const char* canonical_scene,bool* present);
henka_result sandbox3d_game_authoring_save_restart_checkpoint(
    sandbox3d_game_authoring* authoring,const char* user_root,const char* slot,
    const char* project_id,const char* canonical_scene);
/* Standalone authored route scope. The settings view is borrowed and must
 * outlive the coordinator. Editor settings and document persistence are not
 * altered; only the existing Play/player/dialogue validators consume it. */
henka_result sandbox3d_game_authoring_read_runtime_manifest(
    const sandbox3d_game_authoring* authoring,henka_settings** out_settings);
henka_result sandbox3d_game_authoring_validate_runtime_scope(
    const henka_settings* scope,const char* project_root,henka_scene_document_id* out_player);
henka_result sandbox3d_game_authoring_configure_runtime_scope(
    sandbox3d_game_authoring* authoring,const henka_settings* scope);
/* Standalone-only borrowed project State and authenticated manifest grants;
 * owner outlives this coordinator and every Play host. */
henka_result sandbox3d_game_authoring_configure_project_state(sandbox3d_game_authoring* authoring,
    henka_script_state_store* store,const henka_script_project_state_grant* grants,size_t count);
henka_result sandbox3d_game_authoring_configure_door_states(sandbox3d_game_authoring* authoring,
    const sandbox3d_door_state_binding* bindings,size_t count);

henka_result sandbox3d_game_authoring_restore_progress_snapshot(
    sandbox3d_game_authoring* authoring,const henka_script_progress* progress,const char* scene,bool* present);
henka_result sandbox3d_game_authoring_stage_progress_snapshot(
    const sandbox3d_game_authoring* authoring,henka_script_progress* progress,const char* scene);
henka_result sandbox3d_game_authoring_commit_progress_snapshot(
    const sandbox3d_game_authoring* authoring,henka_script_progress* progress,const char* scene);
henka_result sandbox3d_game_authoring_read_live_state(
    const sandbox3d_game_authoring* authoring,henka_script_state_identity identity,uint32_t key,
    henka_script_state_value* out_value,bool* present);
henka_result sandbox3d_game_authoring_validate_player_spawn(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id expected);
/* State access stays behind the authoring coordinator. Both operations reject
 * while Play is active; callers cannot mutate or inspect the borrowed runtime
 * store through a raw pointer and bypass the Edit-vs-Play lock. */
henka_result sandbox3d_game_authoring_set_script_state_value(
    sandbox3d_game_authoring* authoring,
    henka_script_state_identity identity,
    uint32_t key,
    henka_script_state_value value);
henka_result sandbox3d_game_authoring_get_script_state_value(
    const sandbox3d_game_authoring* authoring,
    henka_script_state_identity identity,
    uint32_t key,
    henka_script_state_value* out_value,
    bool* out_present);
const char* sandbox3d_game_authoring_get_relative_path(
    const sandbox3d_game_authoring* authoring);
/* Manual initial-weather association. Binding a saved HWTK stages the
 * document and applies the exact initial sample to the editing scene;
 * unbinding leaves the current weather intact. No automatic Play clock. */
henka_result sandbox3d_game_authoring_bind_weather(sandbox3d_game_authoring* authoring,
    const char* project_root,const char* asset_path,uint64_t initial_tick);
henka_result sandbox3d_game_authoring_get_weather_binding(const sandbox3d_game_authoring* authoring,
    henka_scene_document_weather_binding* out_binding);

henka_scene* sandbox3d_game_authoring_get_authoring_scene(
    const sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_get_player_eye(
    const sandbox3d_game_authoring* authoring, henka_scene_document_id* out_id, henka_vec3* out_eye);
henka_scene* sandbox3d_game_authoring_get_play_scene(
    const sandbox3d_game_authoring* authoring);

henka_result sandbox3d_game_authoring_get_play_weather(const sandbox3d_game_authoring* authoring,
    sandbox3d_play_weather_view* out_view);
sandbox3d_play_session_state sandbox3d_game_authoring_get_play_state(
    const sandbox3d_game_authoring* authoring);
/* Native billiards configuration is scoped to an explicitly opted-in
 * authored runtime scene; these operations never access Edit pose state. */
henka_result sandbox3d_game_authoring_configure_billiards(sandbox3d_game_authoring* authoring,
    const sandbox3d_billiards_binding* binding);
henka_result sandbox3d_game_authoring_billiards_open(sandbox3d_game_authoring* authoring,
    henka_ray ray,henka_scene_document_id actor);
henka_result sandbox3d_game_authoring_billiards_close(sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_billiards_get_view(const sandbox3d_game_authoring* authoring,
    sandbox3d_billiards_view* view);
henka_result sandbox3d_game_authoring_billiards_shoot(sandbox3d_game_authoring* authoring,
    henka_vec3 direction,float power);
henka_result sandbox3d_game_authoring_billiards_respot(sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_billiards_new_rack(sandbox3d_game_authoring* owner);
henka_result sandbox3d_game_authoring_configure_air_hockey(sandbox3d_game_authoring* authoring,
    const sandbox3d_air_hockey_binding* binding);
henka_result sandbox3d_game_authoring_air_hockey_open(sandbox3d_game_authoring* authoring,
    henka_ray ray,henka_scene_document_id actor);
henka_result sandbox3d_game_authoring_air_hockey_close(sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_air_hockey_input(sandbox3d_game_authoring* authoring,henka_vec2 direction);
henka_result sandbox3d_game_authoring_air_hockey_reset(sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_air_hockey_get_view(const sandbox3d_game_authoring* authoring,
    sandbox3d_air_hockey_view* out);
henka_result sandbox3d_game_authoring_configure_foosball(sandbox3d_game_authoring* authoring,const sandbox3d_foosball_binding* binding);
henka_result sandbox3d_game_authoring_foosball_open(sandbox3d_game_authoring* authoring,henka_ray ray,henka_scene_document_id actor);
henka_result sandbox3d_game_authoring_foosball_close(sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_foosball_input(sandbox3d_game_authoring* authoring,unsigned row,henka_vec2 input);
henka_result sandbox3d_game_authoring_foosball_serve(sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_foosball_reset(sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_foosball_get_view(const sandbox3d_game_authoring* authoring,sandbox3d_foosball_view* out);


henka_result sandbox3d_game_authoring_start_play(
    sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_pause_play(
    sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_resume_play(
    sandbox3d_game_authoring* authoring);
/* Standalone startup-scene dialogue manifest bindings. Each loaded
 * dialogue is independent of the authored file, scoped by stable document
 * identity. The caller owns the array and its runtime instances. */
typedef struct sandbox3d_game_dialogue_binding
{
    henka_scene_document_id document_id;
    henka_dialogue* dialogue;
    uint64_t delivered_revision;
    bool automatic_only;
    void* choice_gate_context; /* native host-owned context, retired after graph */
} sandbox3d_game_dialogue_binding;
henka_result sandbox3d_game_authoring_load_dialogue_bindings(
    const sandbox3d_game_authoring* authoring,
    sandbox3d_game_dialogue_binding** out_bindings,size_t* out_count);
/* Append one already-authorized non-interactable automatic-only target
 * using the same graph creation authority as ordinary bindings. */
henka_result sandbox3d_game_authoring_append_automatic_dialogue(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id target_id,const char* graph_path,
    sandbox3d_game_dialogue_binding** bindings,size_t* count);
henka_result sandbox3d_game_authoring_try_automatic_dialogue(
    sandbox3d_game_authoring* authoring,sandbox3d_game_dialogue_binding* binding,
    henka_scene_document_id actor_id,const henka_automatic_dialogue_trigger* trigger,henka_dialogue_event* out_event);
/* Editor Play captures the effective staged startup-scene namespace before
 * starting. Playing another scene yields no bindings; no manifest is written. */
henka_result sandbox3d_game_authoring_load_dialogue_bindings_preview(
    const sandbox3d_game_authoring* authoring,
    sandbox3d_game_dialogue_binding** out_bindings,size_t* out_count);
void sandbox3d_game_authoring_destroy_dialogue_bindings(
    sandbox3d_game_dialogue_binding* bindings,size_t count);

/* The binding owns its delivery receipt across dialogue reentry. */
henka_result sandbox3d_game_authoring_dispatch_dialogue(
    sandbox3d_game_authoring* authoring,sandbox3d_game_dialogue_binding* binding,
    henka_scene_document_id actor_id,const henka_dialogue_event* event);

/* Query/dispatch only against the isolated active Play scene, never Edit. */
henka_result sandbox3d_game_authoring_query_interaction(
    const sandbox3d_game_authoring* authoring, henka_ray ray,
    henka_scene_document_id actor_id, sandbox3d_play_interaction_target* out_target);
henka_result sandbox3d_game_authoring_query_available_interaction(
    const sandbox3d_game_authoring* authoring,henka_ray ray,
    henka_scene_document_id actor_id,sandbox3d_play_interaction_target* out_target);
henka_result sandbox3d_game_authoring_interact(
    sandbox3d_game_authoring* authoring, henka_ray ray,
    henka_scene_document_id actor_id, sandbox3d_play_interaction_target* out_target);
/* Explicitly activates a saved clip slot in the independent Play scene.
 * Never auto-plays the editor's current slot or mutates the authored files.
 * A failed request retains the preceding runtime animation and geometry. */
henka_result sandbox3d_game_authoring_play_native_clip(
    sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    size_t slot,henka_skeletal_playback mode);
#include "gait_profile.h"
/* Committed source while fading. A manual override or Stop clears it. */
typedef struct sandbox3d_gait_observation
{
    const char* state;
    uint64_t fixed_tick;
    double phase_fraction;
    double incoming_fraction;
    double local_yaw;
} sandbox3d_gait_observation;
bool sandbox3d_game_authoring_observe_gait(const sandbox3d_game_authoring* authoring,
    henka_scene_document_id actor,sandbox3d_gait_observation* out);

/* Read a committed model-space joint for contact and attachments. */
henka_result sandbox3d_game_authoring_get_native_joint_model(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id actor,
    size_t joint,henka_mat4* out);
henka_result sandbox3d_game_authoring_bind_gait(sandbox3d_game_authoring* authoring,
    henka_scene_document_id actor,const sandbox3d_gait_profile* profile);
/* Fade an activated actor to a saved slot from its Play snapshot, starting
 * at destination time zero. Nested fades are rejected. State reports the
 * source slot until the final fixed tick commits the destination mesh. */
henka_result sandbox3d_game_authoring_transition_native_clip(
    sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    size_t slot,henka_skeletal_playback mode,uint64_t fade_ms);
typedef struct sandbox3d_native_fade
{
    size_t target_slot;
    uint64_t target_phase_ms;
    uint64_t elapsed_ms;
    uint64_t duration_ms;
} sandbox3d_native_fade;

/* True only for a pending fade. A false result clears a supplied output. */
bool sandbox3d_game_authoring_get_native_fade(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    sandbox3d_native_fade* out);
henka_result sandbox3d_game_authoring_get_native_clip_state(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    size_t* out_slot,uint64_t* out_phase,bool* out_playing);
/* Elapsed wall time while running. Explicit stepping remains one tick. */
henka_result sandbox3d_game_authoring_advance_play(
    sandbox3d_game_authoring* authoring, double delta_seconds);
henka_result sandbox3d_game_authoring_tick_play(
    sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_step_play(
    sandbox3d_game_authoring* authoring);
henka_result sandbox3d_game_authoring_stop_play(
    sandbox3d_game_authoring* authoring);
bool sandbox3d_game_authoring_is_play_locked(
    const sandbox3d_game_authoring* authoring);

#endif

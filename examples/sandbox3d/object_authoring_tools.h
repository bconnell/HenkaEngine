#ifndef SANDBOX3D_OBJECT_AUTHORING_TOOLS_H
#define SANDBOX3D_OBJECT_AUTHORING_TOOLS_H

#include <stdbool.h>
#include <stddef.h>

#include <henka/authoring_mesh.h>
#include <henka/authoring_modeling.h>
#include <henka/authoring_modifiers.h>
#include <henka/authoring_topology.h>
#include <henka/authoring_uv.h>
#include <henka/authoring_sculpt.h>
#include <henka/skin_binding.h>
#include <henka/skeletal_player.h>
#include <henka/engine.h>
#include <henka/camera.h>
#include <henka/model.h>
#include <henka/physics.h>
#include <henka/scene.h>
#include <henka/scene_document.h>

#include "uv_paint.h"
#include "sculpt_capture.h"
typedef struct sandbox3d_authoring_object sandbox3d_authoring_object;
sandbox3d_paint* sandbox3d_authoring_paint(sandbox3d_authoring_object* object);
/* The single native paint atlas targets the default material base-color UV0. */
bool sandbox3d_authoring_paint_uses_default_uv0(const sandbox3d_authoring_object* object);

typedef enum sandbox3d_authoring_selection_mode
{
    SANDBOX3D_AUTHORING_SELECTION_VERTEX = 0,
    SANDBOX3D_AUTHORING_SELECTION_EDGE,
    SANDBOX3D_AUTHORING_SELECTION_FACE
} sandbox3d_authoring_selection_mode;

typedef enum sandbox3d_authoring_selection_query_kind
{
    SANDBOX3D_AUTHORING_SELECTION_QUERY_BOUNDARY = 0,
    SANDBOX3D_AUTHORING_SELECTION_QUERY_HARD_EDGE,
    SANDBOX3D_AUTHORING_SELECTION_QUERY_MATERIAL_REGION,
    SANDBOX3D_AUTHORING_SELECTION_QUERY_FACE_SIDE_COUNT,
    SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_NORMAL,
    SANDBOX3D_AUTHORING_SELECTION_QUERY_SIMILAR_MATERIAL_REGION
} sandbox3d_authoring_selection_query_kind;

typedef struct sandbox3d_authoring_selection_query
{
    sandbox3d_authoring_selection_query_kind kind;
    uint32_t material_region;
    size_t face_side_count;
    float minimum_normal_dot;
} sandbox3d_authoring_selection_query;

typedef enum sandbox3d_authoring_pivot_mode
{
    SANDBOX3D_AUTHORING_PIVOT_MEDIAN = 0,
    SANDBOX3D_AUTHORING_PIVOT_ACTIVE,
    SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL
} sandbox3d_authoring_pivot_mode;

typedef enum sandbox3d_authoring_orientation_mode
{
    SANDBOX3D_AUTHORING_ORIENTATION_WORLD = 0,
    SANDBOX3D_AUTHORING_ORIENTATION_LOCAL,
    SANDBOX3D_AUTHORING_ORIENTATION_NORMAL
} sandbox3d_authoring_orientation_mode;

/* Describes a bounded, local-space vertex-region transform.  The operation
 * preserves the source topology and material regions while publishing the
 * changed mesh through the same scene, history, bounds, and physics
 * transaction used by the other native modeling tools. */
typedef struct sandbox3d_authoring_region_transform
{
    henka_vec3 minimum;
    henka_vec3 maximum;
    henka_vec3 pivot;
    henka_vec3 scale;
    henka_vec3 offset;
} sandbox3d_authoring_region_transform;

/* Returns all active non-helper entities in scene enumeration order. */
size_t sandbox3d_object_authoring_collect_user_entities(
    const henka_scene* scene,
    henka_entity* out_entities,
    size_t capacity);

/* Returns whether an entity is a valid non-helper target for editor mutation. */
bool sandbox3d_object_authoring_can_edit_entity(
    const henka_scene* scene,
    henka_entity entity);

/* Duplicates the complete scene-owned object state and leaves the source unchanged. */
henka_result sandbox3d_object_authoring_duplicate_entity(
    henka_scene* scene,
    henka_entity source,
    const char* duplicate_name,
    henka_entity* out_duplicate);

/* A scene-connected authoring source of truth for one editable entity.
 * The bridge owns its mesh, history, and evaluated render mesh. A zero
 * history_steps policy retains all checkpoints; positive values explicitly
 * select retention, including the initial checkpoint. */
henka_result sandbox3d_authoring_object_create_box(
    henka_engine* engine,
    henka_scene* scene,
    henka_entity entity,
    float width,
    float height,
    float depth,
    const henka_authoring_mesh_desc* mesh_desc,
    size_t history_steps,
    sandbox3d_authoring_object** out_object);
/* Creates an independent authoring bridge by cloning an existing source mesh.
 * The clone owns its topology, history, evaluated render mesh, and scene
 * replacement; the caller retains ownership of the source. */
henka_result sandbox3d_authoring_object_create_from_mesh(
    henka_engine* engine,
    henka_scene* scene,
    henka_entity entity,
    const henka_authoring_mesh* source,
    size_t history_steps,
    sandbox3d_authoring_object** out_object);
/* Builds a user-owned authoring source from one validated imported model
 * primitive. The caller retains the imported source data; the bridge owns the
 * converted topology and publishes its evaluated mesh transactionally. */
henka_result sandbox3d_authoring_object_create_from_model_primitive(
    henka_engine* engine,
    henka_scene* scene,
    henka_entity entity,
    const henka_model_scene_primitive* primitive,
    size_t history_steps,
    sandbox3d_authoring_object** out_object);
/* Native OBJ import uses explicit loader provenance, never infers polygon
 * identity from adjacent draw triangles. Concave/nonplanar/other incompatible
 * n-gons stay triangulated; file import releases source ownership on return. */
henka_result sandbox3d_authoring_object_create_from_model_data(
    henka_engine* engine,henka_scene* scene,henka_entity entity,
    const henka_model_data* model,const henka_obj_polygon_provenance* provenance,
    size_t history_steps,sandbox3d_authoring_object** out_object);
henka_result sandbox3d_authoring_object_create_from_obj(
    henka_engine* engine,henka_scene* scene,henka_entity entity,const char* path,
    size_t history_steps,sandbox3d_authoring_object** out_object);
void sandbox3d_authoring_object_destroy(sandbox3d_authoring_object* object);
/* In-place scene publication keeps the scene address stable but moves
 * its contents. Validate every owner against its destination before any
 * retarget; commit only after this preflight in the synchronous swap. */
/* Borrowed scene mesh restored when the editable owner is retired. */
const henka_mesh* sandbox3d_authoring_object_get_previous_scene_mesh(const sandbox3d_authoring_object* object);
bool sandbox3d_authoring_object_can_retarget_scene(
    const sandbox3d_authoring_object* object,const henka_scene* destination);
void sandbox3d_authoring_object_retarget_scene_prevalidated(
    sandbox3d_authoring_object* object,henka_scene* destination);
/* Borrow a body that a separate validated editor-box checkpoint will update.
 * This prepare step does not change any physics state. */
henka_result sandbox3d_authoring_object_prepare_existing_box_binding(
    sandbox3d_authoring_object* object,henka_physics_world* world,
    henka_physics_body_id body,const henka_scene* linked_scene);
henka_entity sandbox3d_authoring_object_get_entity(const sandbox3d_authoring_object* object);
const henka_authoring_mesh* sandbox3d_authoring_object_get_mesh(const sandbox3d_authoring_object* object);
/* Borrowed visible geometry, including an active preview. Never use as committed source. */
const henka_authoring_mesh* sandbox3d_authoring_object_get_display_mesh(const sandbox3d_authoring_object* object);
/* Identifies the published source/evaluated-render pair.  It advances only
 * after a successful transactional authoring publication or reload. */
uint64_t sandbox3d_authoring_object_get_geometry_revision(
    const sandbox3d_authoring_object* object);
/* Native geometry scene checkpoint. A NULL output mesh means the exact
 * committed revision is already referenced by this document source. Rich
 * authoring state not representable by HAMS alone fails closed. */
henka_result sandbox3d_authoring_object_get_scene_geometry(
    const sandbox3d_authoring_object* object,
    const henka_scene_document_object* document_object,
    const henka_authoring_mesh** out_mesh);
/* Committed HAMS and optional editable recipe/working-paint metadata.
 * Caller owns the returned settings; NULL mesh means both checkpoints match.
 * force requests a fresh generation if either prior file has disappeared. */
henka_result sandbox3d_authoring_object_get_scene_source_snapshot(
    const sandbox3d_authoring_object* object,const henka_scene_document_object* document_object,
    bool force,const henka_authoring_mesh** out_mesh,henka_settings** out_metadata);
/* Before reusing a saved generation, prove its exact HAMS bytes and
 * decoded settings still equal the editor checkpoint. A missing or changed
 * source requests a fresh immutable generation; existing bytes stay intact. */
henka_result sandbox3d_authoring_object_scene_checkpoint_matches(
    const sandbox3d_authoring_object* object,const char* root,
    const henka_scene_document_object* document_object,bool* out_matches);
void sandbox3d_authoring_object_mark_scene_source_saved(
    sandbox3d_authoring_object* object,const henka_scene_document_object* document_object,
    henka_settings** owned_metadata);
/* UI hint only; exact current project metadata is revalidated at commit.
 * Never reads files or evaluates geometry during the inspector frame. */
bool sandbox3d_authoring_object_saved_material_triangle_candidate(
    const sandbox3d_authoring_object* object,const henka_scene_document_object* document_object);
void sandbox3d_authoring_object_mark_scene_geometry_saved(
    sandbox3d_authoring_object* object,
    const henka_scene_document_object* document_object);
/* Recreates the editable owner from the committed HAMS source in an isolated
 * scene candidate. Rendering/ownership publication is transactional; failure
 * does not replace the existing entity mesh. */
/* Internal candidate editor hydration of a verified derived root.
 * Call only with the coordinator's admitted root mesh. Does not make
 * the root an independent authored source or change the canonical HMeta. */
henka_result sandbox3d_authoring_object_restore_verified_assembly_geometry(
    henka_engine* engine,henka_scene* scene,henka_entity entity,
    const char* project_root,const henka_authoring_mesh* verified_mesh,
    size_t history_steps,sandbox3d_authoring_object** out_object);
henka_result sandbox3d_authoring_object_restore_scene_geometry(
    henka_engine* engine, henka_scene* scene, henka_entity entity,
    const char* project_root,const henka_scene_document_object* document_object,
    size_t history_steps,sandbox3d_authoring_object** out_object);

#if defined(HENKA_SANDBOX3D_TEST_SEAM)
/* Test-only seam for deterministic revision-exhaustion coverage. */
henka_result sandbox3d_authoring_object_force_geometry_revision_for_testing(
    sandbox3d_authoring_object* object,
    uint64_t revision);
#endif
/* Presents an owned candidate without replacing the authoritative source or
 * creating an undo entry.  The candidate is retained only after success; the
 * caller retains ownership on failure. */
henka_result sandbox3d_authoring_object_preview_candidate(
    sandbox3d_authoring_object* object,
    henka_authoring_mesh* candidate);
/* Rig draft and binding are owned by this authoring session. Binding locks
 * rest hierarchy edits. Geometry publications invalidate the binding by
 * revision without discarding weights; explicit unbind is required. */
const henka_skeleton* sandbox3d_authoring_object_get_rig(const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_set_rig(sandbox3d_authoring_object* object,
    const henka_skeleton* skeleton);
const henka_skin_binding* sandbox3d_authoring_object_get_skin_binding(const sandbox3d_authoring_object* object);
bool sandbox3d_authoring_object_skin_binding_is_current(const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_bind_skin(sandbox3d_authoring_object* object,size_t influences);
/* Saves the immutable bound rest source, even if the object's current
 * geometry revision is stale. Never saves posed display geometry. */
henka_result sandbox3d_authoring_object_save_binding(const sandbox3d_authoring_object* object,
    const char* path);
/* Creates an independent scene-connected authoring object from an HSKN
 * asset. The supplied scene entity must be new/unowned by another bridge;
 * output must be empty. Failure preserves the previous scene state. */
henka_result sandbox3d_authoring_object_create_from_binding_file(henka_engine* engine,
    henka_scene* scene,henka_entity entity,const char* path,size_t history_steps,
    sandbox3d_authoring_object** out_object);
henka_result sandbox3d_authoring_object_unbind_skin(sandbox3d_authoring_object* object);
/* Explicit stroke transaction; individual numeric weight commands also
 * acquire an edit automatically when no stroke is open. */
bool sandbox3d_authoring_object_has_weight_edit(const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_begin_weight_edit(sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_finish_weight_edit(sandbox3d_authoring_object* object,bool cancel);
henka_result sandbox3d_authoring_object_undo_weights(sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_redo_weights(sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_clear_weight_history(sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_paint_skin(sandbox3d_authoring_object* object,
    const henka_skin_brush* brush,size_t* changed);
/* Captured screen segments retain every sample at intervals no larger
 * than the caller's positive spacing. Work can be consumed incrementally
 * without changing spacing.
 * Queue owns segment storage; zero initialize and clear at stroke end. */
typedef struct sandbox3d_weight_stroke_segment sandbox3d_weight_stroke_segment;
typedef struct sandbox3d_weight_stroke_queue
{
    sandbox3d_weight_stroke_segment* segments;
    size_t head;
    size_t count;
    size_t capacity;
} sandbox3d_weight_stroke_queue;
typedef struct sandbox3d_weight_stroke_sample
{
    henka_vec2 point;
    henka_camera camera;
    henka_skin_brush brush;
    int width;
    int height;
} sandbox3d_weight_stroke_sample;
henka_result sandbox3d_weight_stroke_enqueue(sandbox3d_weight_stroke_queue* queue,
    henka_vec2 previous,henka_vec2 current,bool initial,const henka_camera* camera,
    int width,int height,const henka_skin_brush* brush,float spacing,bool* added);
bool sandbox3d_weight_stroke_peek(const sandbox3d_weight_stroke_queue* queue,
    sandbox3d_weight_stroke_sample* sample);
void sandbox3d_weight_stroke_consume(sandbox3d_weight_stroke_queue* queue);
void sandbox3d_weight_stroke_clear(sandbox3d_weight_stroke_queue* queue);
/* Return the nearest committed surface hit in object coordinates. */
henka_result sandbox3d_authoring_surface_uv(const sandbox3d_authoring_object* object,
    henka_ray ray, float maximum_distance, henka_vec2* output);
typedef struct sandbox3d_projection_stroke
{
    sandbox3d_tile initial, candidate;
    henka_transform world_at_press;
    uintptr_t paint_owner;
    uint64_t paint_revision;
    henka_entity owner;
    uint64_t revision;
    size_t layer;
    unsigned ink, radius;
    bool active, connected, fill;
    henka_authoring_face_id face;
    henka_vec2 uv;
    int column, row;
} sandbox3d_projection_stroke;

henka_result sandbox3d_projection_sample(sandbox3d_projection_stroke* stroke,
    sandbox3d_authoring_object* object, henka_ray ray, float maximum_distance, unsigned ink);
henka_result sandbox3d_projection_segment(sandbox3d_projection_stroke* stroke,
    sandbox3d_authoring_object* object, const henka_camera* camera, int width, int height,
    henka_vec2 start, henka_vec2 end, unsigned ink);

henka_result sandbox3d_projection_commit(sandbox3d_projection_stroke* stroke,
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_project_ink(sandbox3d_authoring_object* object,
    henka_ray ray, float maximum_distance, unsigned ink);
henka_result sandbox3d_authoring_object_surface_point(const sandbox3d_authoring_object* object,
    henka_ray ray,float maximum_distance,henka_vec3* out_point);
/* A world-space ray locates the nearest exact triangle hit on the committed
 * rest mesh (same tessellation as native face picking). Brush center is
 * replaced by the model-space hit. A miss never changes the weights. */
henka_result sandbox3d_authoring_object_paint_skin_ray(sandbox3d_authoring_object* object,
    henka_ray ray,float maximum_distance,const henka_skin_brush* brush,size_t* changed);
/* Apply the queued camera/pixel brush sample exactly as the viewport does. */
henka_result sandbox3d_authoring_object_paint_skin_screen_sample(sandbox3d_authoring_object* object,
    const sandbox3d_weight_stroke_sample* sample,size_t* changed);
henka_result sandbox3d_authoring_object_set_skin_weights(sandbox3d_authoring_object* object,
    henka_authoring_vertex_id vertex,const henka_skin_weights* weights);
bool sandbox3d_authoring_object_has_skin_preview(const sandbox3d_authoring_object* object);
/* Borrowed read-only pose, valid until object mutation or destruction. */
const henka_skeleton_pose* sandbox3d_authoring_object_borrow_skin_preview_pose(
    const sandbox3d_authoring_object* object);
/* Deep copy into an initialized owning pose; failure preserves output. */
henka_result sandbox3d_authoring_object_get_skin_preview_pose(const sandbox3d_authoring_object* object,
    henka_skeleton_pose* out);
/* Joint motion is provisional. Keep a paused cursor until release.
 * A non-null baseline restores a previous preview on cancellation. */
henka_result sandbox3d_authoring_object_preview_joint_drag(sandbox3d_authoring_object* object,
    const henka_skeleton_pose* pose);
henka_result sandbox3d_authoring_object_finish_joint_drag(sandbox3d_authoring_object* object,
    const henka_skeleton_pose* baseline);
henka_result sandbox3d_authoring_object_preview_skin(sandbox3d_authoring_object* object,
    const henka_skeleton_pose* pose);
/* Exact rig compatibility is mandatory for clip previews. Playback cursor
 * advancement is committed only after the visible render preview succeeds. */
henka_result sandbox3d_authoring_object_preview_clip(sandbox3d_authoring_object* object,
    const henka_skeletal_clip* clip,uint64_t tick,henka_skeletal_playback mode);
henka_result sandbox3d_authoring_object_preview_player(sandbox3d_authoring_object* object,
    const henka_skeletal_player* player);
henka_result sandbox3d_authoring_object_advance_player(sandbox3d_authoring_object* object,
    henka_skeletal_player* player,uint64_t elapsed);
/* Expandable clip slots. Eight initially empty slots are a convenience,
 * not a maximum. Slot selection restores rest geometry; playback and
 * transitions pin mutations. Appending retains all existing clip identities. */
size_t sandbox3d_authoring_object_get_clip_slot_count(const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_append_clip_slot(sandbox3d_authoring_object* object);
size_t sandbox3d_authoring_object_get_clip_slot(const sandbox3d_authoring_object* object);
const henka_skeletal_clip* sandbox3d_authoring_object_get_clip_at(const sandbox3d_authoring_object* object,size_t slot);
henka_result sandbox3d_authoring_object_select_clip_slot(sandbox3d_authoring_object* object,size_t slot);
henka_result sandbox3d_authoring_object_crossfade_clip(sandbox3d_authoring_object* object,
    size_t target,henka_skeletal_playback mode,uint64_t tick,uint64_t fade_duration);
henka_result sandbox3d_authoring_object_resume_animation(sandbox3d_authoring_object* object);
const henka_skeletal_clip* sandbox3d_authoring_object_get_clip(const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_create_clip(sandbox3d_authoring_object* object,uint32_t duration);
/* Explicit authored gameplay start is independent of editor clip selection.
 * An occupied slot and current skin binding are required to enable it.
 * Disable before discarding its configured clip or unbinding the skin. */
henka_result sandbox3d_authoring_object_get_startup_clip(
    const sandbox3d_authoring_object* object,bool* enabled,size_t* slot,
    henka_skeletal_playback* mode);
henka_result sandbox3d_authoring_object_set_startup_clip(
    sandbox3d_authoring_object* object,bool enabled,size_t slot,henka_skeletal_playback mode);
henka_result sandbox3d_authoring_object_discard_clip(sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_load_clip(sandbox3d_authoring_object* object,const char* path);
henka_result sandbox3d_authoring_object_save_clip(const sandbox3d_authoring_object* object,const char* path);
henka_result sandbox3d_authoring_object_add_clip_contact(sandbox3d_authoring_object* object,
    const henka_skeletal_contact* contact);
henka_result sandbox3d_authoring_object_remove_clip_contact(sandbox3d_authoring_object* object,
    uint32_t effector,uint32_t start);
henka_result sandbox3d_authoring_object_set_clip_duration(sandbox3d_authoring_object* object,uint32_t duration);
henka_result sandbox3d_authoring_object_record_clip_key(sandbox3d_authoring_object* object,
    uint32_t bone,uint32_t tick,henka_skeletal_interpolation interpolation);
henka_result sandbox3d_authoring_object_remove_clip_key(sandbox3d_authoring_object* object,uint32_t bone,uint32_t tick);
henka_result sandbox3d_authoring_object_move_clip_key(sandbox3d_authoring_object* object,uint32_t bone,uint32_t from,uint32_t to);
bool sandbox3d_authoring_object_animation_playing(const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_get_animation_player(const sandbox3d_authoring_object* object,
    henka_skeletal_player* out);
henka_result sandbox3d_authoring_object_start_animation(sandbox3d_authoring_object* object,
    uint64_t tick,henka_skeletal_playback mode,bool playing);
henka_result sandbox3d_authoring_object_pause_animation(sandbox3d_authoring_object* object);
/* Bounded frame interval in [0,60] seconds; preserves fractional ms and
 * commits the clock only after the actual scene preview succeeds. */
henka_result sandbox3d_authoring_object_tick_animation(sandbox3d_authoring_object* object,double seconds);
/* Selection is captured at evaluation. Success with zero flips creates no preview. */
bool sandbox3d_authoring_object_has_region_preview(const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_preview_retopology_region(
    sandbox3d_authoring_object* object,const henka_authoring_modifier* operation,size_t* out_flips);
/* Evaluate a modifier stack from the committed source and publish only
 * its preview. An unrelated active modeling preview is never replaced. */
henka_result sandbox3d_authoring_object_preview_modifiers(
    sandbox3d_authoring_object* object,const henka_authoring_modifier* modifiers,
    size_t count,henka_authoring_modifier_report* out_report);
/* Replace only an existing modifier preview. Failure retains the previous
 * visible candidate and original cancellation baseline. An empty stack
 * previews the source without committing it. */
henka_result sandbox3d_authoring_object_refresh_modifier_preview(
    sandbox3d_authoring_object* object,const henka_authoring_modifier* modifiers,
    size_t count,henka_authoring_modifier_report* out_report);
/* Snapshot the exact ordered descriptors associated with the visible modifier
 * candidate. Unrelated previews do not expose a modifier recipe. */
henka_result sandbox3d_authoring_object_get_preview_modifier_recipe(
    const sandbox3d_authoring_object* object,henka_authoring_modifier_recipe* out_recipe);
/* The object owns its reusable recipe independently of baked geometry.
 * Setting a recipe does not change the source, scene or undo history. */
henka_result sandbox3d_authoring_object_set_modifier_recipe(
    sandbox3d_authoring_object* object,const henka_authoring_modifier_recipe* recipe);
henka_result sandbox3d_authoring_object_get_modifier_recipe(
    const sandbox3d_authoring_object* object,henka_authoring_modifier_recipe* out_recipe);
/* Evaluate an ordered sculpt stroke on the committed source; no-op strokes
 * report success without installing a preview. */
henka_result sandbox3d_authoring_object_preview_sculpt(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* dabs,
    size_t dab_count, henka_authoring_sculpt_report* out_report);
/* The preview retains this explicit local-axis mask for subsequent live
 * dabs; committed geometry and ordinary preview APIs remain unchanged. */
henka_result sandbox3d_authoring_object_preview_sculpt_with_symmetry(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* dabs,
    size_t dab_count, uint32_t symmetry_axes, henka_authoring_sculpt_report* out_report);
/* Only the interactive sculpt tool may continue its existing preview. The
 * ordinary hit and preview APIs retain their committed-only semantics. */
henka_result sandbox3d_authoring_object_sculpt_hit(const sandbox3d_authoring_object* object,
    henka_ray ray, float maximum_distance, henka_vec3* out_point);
henka_result sandbox3d_sculpt_segment(sandbox3d_sculpt_capture* stroke,
    sandbox3d_authoring_object* object,henka_vec2 start,henka_vec2 end,bool final);
henka_result sandbox3d_authoring_object_extend_sculpt(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* dab,
    henka_authoring_sculpt_report* out_report);
/* Capture committed centers in selection order and preview one atomic stroke. */
henka_result sandbox3d_authoring_object_preview_selected_sculpt(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* brush,
    henka_authoring_sculpt_report* out_report);
henka_result sandbox3d_authoring_object_preview_selected_sculpt_with_symmetry(
    sandbox3d_authoring_object* object, const henka_authoring_sculpt_dab* brush,
    uint32_t symmetry_axes, henka_authoring_sculpt_report* out_report);
/* Export the visible sculpt while preserving the live preview, committed rest
 * source and history. Only a new, named file in the supplied root is allowed. */
henka_result sandbox3d_authoring_object_save_sculpt_preset(
    const sandbox3d_authoring_object* object,const char* root,const char* name);
henka_result sandbox3d_authoring_object_preview_sculpt_preset(
    sandbox3d_authoring_object* object,const char* root,const char* name);
bool sandbox3d_authoring_object_has_sculpt_preview(const sandbox3d_authoring_object* object);
bool sandbox3d_authoring_object_has_modifier_preview(const sandbox3d_authoring_object* object);
bool sandbox3d_authoring_object_has_preview(
    const sandbox3d_authoring_object* object);
/* Publishes the active preview candidate as one source/render/history/
 * physics transaction. */
henka_result sandbox3d_authoring_object_commit_preview(
    sandbox3d_authoring_object* object);
/* Commit a face preview together with an exact, sorted, nonempty result
 * selection and its history record. No fallible selection work follows
 * publication; the first result face becomes active. */
henka_result sandbox3d_authoring_object_commit_preview_with_face_selection(
    sandbox3d_authoring_object* object,
    const henka_authoring_face_id* face_ids, size_t face_count);
/* Commit a preview and switch to an exact sorted vertex result selection,
 * with selection storage/history admitted before source publication. */
henka_result sandbox3d_authoring_object_commit_preview_with_vertex_selection(
    sandbox3d_authoring_object* object,
    const henka_authoring_vertex_id* vertex_ids, size_t vertex_count);
/* Commit exact sorted edge result selection and active identity atomically. */
henka_result sandbox3d_authoring_object_commit_preview_with_edge_selection(
    sandbox3d_authoring_object* object, const henka_authoring_edge_id* edge_ids,
    size_t edge_count, henka_authoring_edge_id active_id);
/* Restores the authoritative source/render/bounds state and discards the
 * active preview without changing history. */
henka_result sandbox3d_authoring_object_cancel_preview(
    sandbox3d_authoring_object* object);
/* Reconstructs compatible triangle pairs as authoring quads through the
 * normal scene/render/history/physics transaction. */
henka_result sandbox3d_authoring_object_recover_quads(
    sandbox3d_authoring_object* object,
    float minimum_normal_dot,
    float minimum_diagonal_ratio,
    float uv_epsilon,
    size_t* out_recovered_pairs);
/* Borrows validated corners until the next mesh change. */
henka_result sandbox3d_authoring_object_face_loop(
    const sandbox3d_authoring_object* object,
    henka_authoring_face_id face_id,
    const henka_authoring_vertex_id** out_vertices,
    size_t* out_count);

/* Copies one active face's authoritative ordered corner loop without
 * inferring order from IDs or screen-space coordinates.  The accessor fails
 * closed when the face is missing, malformed, over the bounded capacity, or
 * references a missing/duplicate vertex. */
henka_result sandbox3d_authoring_object_get_face_ordered_corners(
    const sandbox3d_authoring_object* object,
    henka_authoring_face_id face_id,
    henka_authoring_vertex_id* out_vertices,
    size_t vertex_capacity,
    size_t* out_count);
/* Returns the material-region range retained by the evaluated render mesh. */
henka_result sandbox3d_authoring_object_get_render_material_region_range(
    const sandbox3d_authoring_object* object,
    uint32_t* out_min_region,
    uint32_t* out_max_region);
henka_authoring_face_id sandbox3d_authoring_object_get_selected_face(const sandbox3d_authoring_object* object);
void sandbox3d_authoring_object_set_selection_mode(
    sandbox3d_authoring_object* object,
    sandbox3d_authoring_selection_mode mode);
sandbox3d_authoring_selection_mode sandbox3d_authoring_object_get_selection_mode(
    const sandbox3d_authoring_object* object);
void sandbox3d_authoring_object_clear_component_selection(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_select_all_components(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_select_none_components(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_invert_component_selection(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_shrink_component_selection(
    sandbox3d_authoring_object* object);
size_t sandbox3d_authoring_object_get_selected_component_count(
    const sandbox3d_authoring_object* object);
/* Reserves active-mode selection storage without changing the current
 * selection. Operators use this before publishing a topology candidate when
 * the result will select more components than the source. */
henka_result sandbox3d_authoring_object_reserve_component_selection_capacity(
    sandbox3d_authoring_object* object,
    size_t required_count);
/* Returns the most recently picked component in the active topology mode.
 * This is the edit target that receives the strongest viewport cue when a
 * multi-component selection is present. */
uint32_t sandbox3d_authoring_object_get_active_component_id(
    const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_get_selected_component_at(
    const sandbox3d_authoring_object* object,
    size_t ordinal,
    uint32_t* out_id);
henka_result sandbox3d_authoring_object_select_component(
    sandbox3d_authoring_object* object,
    uint32_t component_id,
    bool additive);
/* Atomically replaces the active-mode component selection. IDs must be
 * strictly increasing and active in the current source mesh. */
henka_result sandbox3d_authoring_object_replace_component_selection(
    sandbox3d_authoring_object* object,
    const uint32_t* component_ids,
    size_t component_count,
    uint32_t active_component_id);
/* Records the current component selection in the active authoring-history
 * slot after an operator has published replacement components, so Undo/Redo
 * restores both topology and the user-facing selection state. */
henka_result sandbox3d_authoring_object_record_current_selection(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_select_matching_components(
    sandbox3d_authoring_object* object,
    const sandbox3d_authoring_selection_query* query);
/* Finds the nearest source-authoritative component in the active selection
 * mode without changing selection, active-component, or face state. */
henka_result sandbox3d_authoring_object_find_component(
    const sandbox3d_authoring_object* object,
    henka_ray ray,
    float maximum_distance,
    uint32_t* out_component_id);
/* Optional camera-domain candidate eligibility applied before pointer
 * ranking, while the ordinary raw geometric query remains unchanged. */
typedef bool (*sandbox3d_authoring_component_accept_fn)(void* context,uint32_t component_id);
/* Exact source face surface hit only. Viewport boundary proximity is
 * resolved separately against authored projected edges, not world radius. */
henka_result sandbox3d_authoring_object_find_face_surface_distance(
    const sandbox3d_authoring_object* object,henka_ray ray,float maximum_distance,
    uint32_t* out_component_id,float* out_distance,
    sandbox3d_authoring_component_accept_fn accept,void* context);
henka_result sandbox3d_authoring_object_find_component_distance_filtered(
    const sandbox3d_authoring_object* object,henka_ray ray,float maximum_distance,
    uint32_t* out_component_id,float* out_distance,
    sandbox3d_authoring_component_accept_fn accept,void* context);
henka_result sandbox3d_authoring_object_find_component_distance(
    const sandbox3d_authoring_object* object, henka_ray ray,
    float maximum_distance, uint32_t* out_component_id, float* out_distance);
/* For a previously resolved component ray, normal Vertex/Edge selection
 * tests unrelated source face triangles strictly before the hit. Incident
 * faces and coplanar depth ties do not suppress proximity selection.
 * Face mode retains its existing nearest-surface policy. */
typedef struct sandbox3d_authoring_occlusion sandbox3d_authoring_occlusion;
/* Gesture-local optional acceleration; NULL on a successful prepare means
 * fall back to the reference source walk. Destroy before owner destruction. */
henka_result sandbox3d_authoring_occlusion_prepare(const sandbox3d_authoring_object* object,
    sandbox3d_authoring_occlusion** out);
void sandbox3d_authoring_occlusion_destroy(sandbox3d_authoring_occlusion* prepared);
size_t sandbox3d_authoring_occlusion_bytes(const sandbox3d_authoring_occlusion* prepared);
/* Face queries preserve source slot/fan ordering and the original
 * boundary fallback; scratch slot storage is allocated lazily per gesture. */
henka_result sandbox3d_authoring_object_find_prepared_face_distance(
    const sandbox3d_authoring_object* object,sandbox3d_authoring_occlusion* prepared,
    henka_ray ray,float maximum_distance,uint32_t* out_component_id,float* out_distance);
henka_result sandbox3d_authoring_object_test_prepared_self_occlusion(
    const sandbox3d_authoring_object* object,const sandbox3d_authoring_occlusion* prepared,
    henka_ray ray,uint32_t component_id,float candidate_distance,bool* out_occluded);
henka_result sandbox3d_authoring_object_test_self_occlusion(
    const sandbox3d_authoring_object* object, henka_ray ray,
    uint32_t component_id, float candidate_distance, bool* out_occluded);
henka_result sandbox3d_authoring_object_pick_component(
    sandbox3d_authoring_object* object,
    henka_ray ray,
    float maximum_distance,
    bool additive);
henka_result sandbox3d_authoring_object_move_selected_components(
    sandbox3d_authoring_object* object,
    henka_vec3 offset);
/* Adds one loose vertex through the authoritative source/render/bounds/
 * physics/undo transaction. The operation is generic and does not infer a
 * fixture-specific position or material. */
henka_result sandbox3d_authoring_object_add_loose_vertex(
    sandbox3d_authoring_object* object,
    henka_vec3 position,
    henka_vec2 uv,
    uint32_t material_region,
    henka_authoring_vertex_id* out_vertex_id);
/* Adds one standalone edge between two existing vertices through the
 * authoritative source/render/bounds/physics/undo transaction. Mixed
 * no-face wire-plus-isolated-point sources fail closed at evaluation. */
henka_result sandbox3d_authoring_object_add_loose_edge(
    sandbox3d_authoring_object* object,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    bool hard,
    henka_authoring_edge_id* out_edge_id);
henka_result sandbox3d_authoring_object_apply_add_loose_vertex_candidate(
    henka_authoring_mesh* candidate,
    henka_vec3 position,
    henka_vec2 uv,
    uint32_t material_region,
    henka_authoring_vertex_id* out_vertex_id);
henka_result sandbox3d_authoring_object_apply_add_loose_edge_candidate(
    henka_authoring_mesh* candidate,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    bool hard,
    henka_authoring_edge_id* out_edge_id);
/* Moves the active face selection along its evaluated local-space normal.
 * The shared face vertices are moved once through the normal transactional
 * source, preserving topology continuity while providing a direct profile
 * shaping tool for native-authored geometry. */
henka_result sandbox3d_authoring_object_move_selected_face_normal(
    sandbox3d_authoring_object* object,
    float distance);
/* Moves the vertices touched by the active selection with a bounded
 * topology-aware falloff. The selected vertices receive the full offset;
 * each connected ring up to ring_count receives a linearly reduced offset.
 * The result is published through the normal render, bounds, physics, and
 * undo transaction. */
henka_result sandbox3d_authoring_object_proportional_move_selected_components(
    sandbox3d_authoring_object* object,
    henka_vec3 offset,
    size_t ring_count);
/* Smooths the selected vertices toward their topological-neighbor average
 * through the authoritative source/render/bounds/physics/undo transaction.
 * Only vertex-mode selections are accepted; factor is constrained to [0,1]. */
henka_result sandbox3d_authoring_object_smooth_selected_vertices(
    sandbox3d_authoring_object* object,
    float factor);
henka_result sandbox3d_authoring_object_apply_proportional_move_candidate(
    const henka_authoring_mesh* source,
    henka_authoring_mesh* candidate,
    sandbox3d_authoring_selection_mode selection_mode,
    const uint32_t* selected_ids,
    size_t selected_count,
    henka_vec3 offset,
    size_t ring_count);
/* Adds one topology-adjacent ring to the current vertex, edge, or face
 * selection. The operation is bounded by the editor selection budget and
 * does not mutate mesh topology. */
henka_result sandbox3d_authoring_object_grow_component_selection(
    sandbox3d_authoring_object* object);
/* Expands the active selection through all reachable topology until the
 * bounded editor selection budget is reached or the connected component is
 * complete. This never mutates mesh topology. */
henka_result sandbox3d_authoring_object_select_connected_components(
    sandbox3d_authoring_object* object);
/* Selects the maximal unambiguous connected edge chain through regular quad
 * topology. Adjacent selected loop edges share vertices. Boundaries and poles
 * terminate traversal; malformed/nonmanifold topology fails without
 * replacing the prior selection. */
henka_result sandbox3d_authoring_object_select_edge_loop(
    sandbox3d_authoring_object* object);
/* Selects the maximal unambiguous edge ring by crossing to opposite edges
 * through ordered quad faces. Ring edges need not share vertices. Boundaries
 * and non-quad faces terminate traversal; malformed/nonmanifold topology
 * fails without replacing the prior selection. */
henka_result sandbox3d_authoring_object_select_edge_ring(
    sandbox3d_authoring_object* object);
/* Dissolves one selected compatible interior edge, or a bounded
 * pairwise-disjoint selection of compatible interior edges, through the
 * authoritative source/render/bounds/physics/undo transaction. */
henka_result sandbox3d_authoring_object_dissolve_selected_edge(
    sandbox3d_authoring_object* object);
/* Flips one selected compatible interior triangle edge through the
 * authoritative source/render/bounds/physics/undo transaction. The
 * replacement diagonal becomes the selected edge; boundary, hard, seamed,
 * non-triangle, incompatible-material, and ambiguous edges fail closed. */
henka_result sandbox3d_authoring_object_flip_selected_edge(
    sandbox3d_authoring_object* object);
/* Splits one or a bounded pairwise-disjoint selection of standalone wire
 * edges at their midpoints through the authoritative
 * source/render/bounds/physics/undo transaction. Replacement edges inherit
 * source hard/seam state and become the new edge selection; face-backed,
 * shared-endpoint, duplicate, or capacity-invalid selections fail closed. */
henka_result sandbox3d_authoring_object_split_selected_loose_edge(
    sandbox3d_authoring_object* object);
/* Splits one or a bounded pairwise-disjoint selection of selected face-backed
 * boundary or interior edges at a factor strictly between zero and one
 * through the authoritative source/render, bounds, physics, and undo
 * transaction. The replacement edges become the new edge selection;
 * standalone wire edges continue to use the dedicated midpoint operation
 * above. */
henka_result sandbox3d_authoring_object_split_selected_edge(
    sandbox3d_authoring_object* object,
    float factor);
/* Bridges two selected compatible boundary edges, two equal-length selected
 * boundary chains, or a bounded even selection of independent compatible
 * boundary-chain pairs through the authoritative source/render/bounds/
 * physics/undo transaction. */
henka_result sandbox3d_authoring_object_bridge_selected_boundary_edges(
    sandbox3d_authoring_object* object);
/* Builds, but does not publish, the selected boundary-edge bridge candidate.
 * The caller owns the returned candidate and may pass it to the shared
 * preview transaction or destroy it on failure. */
henka_result sandbox3d_authoring_object_build_selected_boundary_bridge_candidate(
    const sandbox3d_authoring_object* object,
    henka_authoring_mesh** out_candidate,
    henka_authoring_face_id* out_bridge_face_id,
    henka_authoring_modeling_report* out_report);
/* Fills one or more independent selected closed boundary edge loops through
 * the authoritative source/render/bounds/physics/undo transaction. */
henka_result sandbox3d_authoring_object_fill_selected_boundary_loop(
    sandbox3d_authoring_object* object);
/* Deletes one selected face-backed edge, or a bounded pairwise-disjoint set of
 * face-backed edges or standalone wire edges, through the authoritative
 * source/render/bounds/physics/undo transaction. Mixed edge domains and
 * overlapping face-backed selections are rejected without publication. */
henka_result sandbox3d_authoring_object_delete_selected_edge(
    sandbox3d_authoring_object* object);
/* Bevels one selected compatible boundary/interior edge, or a bounded
 * pairwise vertex-disjoint selection of boundary edges on distinct faces,
 * through the authoritative source/render/bounds/physics/undo transaction.
 * Broader interior topology and ambiguous endpoint fans are rejected by the
 * core contract. */
henka_result sandbox3d_authoring_object_bevel_selected_edge(
    sandbox3d_authoring_object* object);
/* Slides the current pairwise vertex-disjoint compatible open edge-loop or
 * closed edge-cycle selection through the authoritative
 * source/render/bounds/physics/undo transaction. */
henka_result sandbox3d_authoring_object_slide_selected_edge_loop(
    sandbox3d_authoring_object* object,
    float factor);
/* Scales the vertices touched by the current component selection around their
 * centroid and publishes the result through the normal transactional source,
 * render, bounds, physics, and undo path. */
henka_result sandbox3d_authoring_object_scale_selected_components(
    sandbox3d_authoring_object* object,
    henka_vec3 scale);
henka_result sandbox3d_authoring_object_scale_selected_components_with_pivot(
    sandbox3d_authoring_object* object,
    henka_vec3 scale,
    sandbox3d_authoring_pivot_mode pivot_mode);
henka_result sandbox3d_authoring_object_rotate_selected_components(
    sandbox3d_authoring_object* object,
    henka_vec3 axis,
    float radians,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode);
/* Transform polygon winding consistently across mirrored selection and gizmos. */
bool sandbox3d_authoring_transform_winding_normal(
    henka_transform transform, henka_vec3 normal, henka_vec3* out_normal);

/* Viewport gizmos use one explicit orthonormal world basis for drawing and
 * transforming selected components. The returned pivot is in world space.
 * Individual face origins display the median handle; each disconnected
 * face is transformed about its own origin when previewed. */
henka_result sandbox3d_authoring_object_get_component_gizmo_frame(
    const sandbox3d_authoring_object* object,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode,
    henka_vec3* out_world_pivot,
    henka_quat* out_world_basis);
henka_result sandbox3d_authoring_object_preview_component_gizmo(
    sandbox3d_authoring_object* object,
    sandbox3d_authoring_pivot_mode pivot_mode,
    henka_quat world_basis,
    henka_vec3 basis_translation,
    henka_quat basis_rotation,
    henka_vec3 basis_scale);
/* Applies the same validated component transform to an already-cloned
 * candidate mesh. Modeling operators use this candidate-only boundary so
 * preview and cancel never publish through the immediate mutation API. */
henka_result sandbox3d_authoring_object_apply_component_transform_candidate(
    const sandbox3d_authoring_object* object,
    henka_authoring_mesh* candidate,
    henka_vec3 scale,
    henka_vec3 axis,
    float radians,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode);
henka_result sandbox3d_authoring_object_transform_vertex_region(
    sandbox3d_authoring_object* object,
    const sandbox3d_authoring_region_transform* transform,
    size_t* out_affected_vertices);
/* Applies a bounded ordered set of local-space region transforms as one
 * scene/render/history/physics transaction. A vertex matched by more than one
 * region receives the transforms in array order and is counted once. */
henka_result sandbox3d_authoring_object_transform_vertex_regions(
    sandbox3d_authoring_object* object,
    const sandbox3d_authoring_region_transform* transforms,
    size_t transform_count,
    size_t* out_affected_vertices);
henka_result sandbox3d_authoring_object_merge_selected_vertices_center(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_merge_selected_vertices_active(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_merge_selected_vertices_by_distance(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_dissolve_selected_vertices(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_delete_selected_vertices(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_connect_selected_vertices(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_bevel_selected_vertices(
    sandbox3d_authoring_object* object);
/* Extrudes one selected connected open boundary vertex fan through the
 * authoritative source/render/bounds/physics/undo transaction. Closed,
 * disconnected, loose-edge, and incompatible-normal fans are rejected; closed
 * fan replacement preserves each source face's material and smoothing state. */
henka_result sandbox3d_authoring_object_extrude_selected_vertex(
    sandbox3d_authoring_object* object,
    float distance);
float sandbox3d_authoring_object_get_bevel_width(
    const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_set_bevel_width(
    sandbox3d_authoring_object* object,
    float width);
float sandbox3d_authoring_object_get_merge_distance(
    const sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_set_merge_distance(
    sandbox3d_authoring_object* object,
    float distance);
henka_result sandbox3d_authoring_object_pick_face(
    sandbox3d_authoring_object* object,
    henka_ray ray,
    float maximum_distance);
henka_result sandbox3d_authoring_object_select_face(
    sandbox3d_authoring_object* object,
    henka_authoring_face_id face_id);
/* Selects the active face whose centroid is furthest along the supplied local
 * axis.  This is a bounded, non-mutating selection aid for caps, extremities,
 * and other authored profiles; it never changes mesh topology. */
henka_result sandbox3d_authoring_object_select_extreme_face(
    sandbox3d_authoring_object* object,
    henka_vec3 local_axis,
    bool maximum);
/* Selects every active face whose centroid lies within band_width of the
 * extreme projection along local_axis.  This is a bounded geometric
 * selection aid for shaping rings, caps, and authored profiles; it never
 * changes topology and preserves the existing transactional selection state
 * when validation or allocation fails. */
henka_result sandbox3d_authoring_object_select_extreme_face_band(
    sandbox3d_authoring_object* object,
    henka_vec3 local_axis,
    bool maximum,
    float band_width);
/* Removes the selected faces as one bounded topology transaction.  The
 * operation fails closed when it would leave no renderable face, preserving
 * the source, evaluated mesh, bounds, physics, and history on failure. */
henka_result sandbox3d_authoring_object_delete_selected_faces(
    sandbox3d_authoring_object* object);
/* Reverses the selected face's winding through the normal source/render/
 * bounds/physics/history transaction while preserving its logical identity,
 * corner UVs, material, and smoothing metadata. */
henka_result sandbox3d_authoring_object_flip_selected_face(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_set_selected_face_material_region(
    sandbox3d_authoring_object* object,
    uint32_t material_region);
/* Binds the selected face's existing material region to a reloadable,
 * manager-owned material asset through the mesh's canonical slot mapping.
 * The asset's source identity is persisted; runtime-only definitions are
 * rejected because they cannot survive reload. */
henka_result sandbox3d_authoring_object_set_selected_face_material_asset(
    sandbox3d_authoring_object* object,
    const henka_material_asset* material_asset);
/* Applies one smooth/flat shading state to every selected face through the
 * canonical source/render/bounds/physics/history transaction. */
henka_result sandbox3d_authoring_object_set_selected_faces_smoothing(
    sandbox3d_authoring_object* object,
    bool smooth);
/* Applies one hard/soft shading boundary state to every selected edge through
 * the canonical source/render/bounds/physics/history transaction. */
henka_result sandbox3d_authoring_object_set_selected_edges_hard(
    sandbox3d_authoring_object* object,
    bool hard);
/* Extrudes every selected face as one bounded topology transaction.  The
 * selected faces are validated before any candidate is published; on failure
 * the source, evaluated mesh, bounds, physics, selection, and history remain
 * unchanged.  The newly created cap faces become the active face selection. */
henka_result sandbox3d_authoring_object_extrude_selected_faces(
    sandbox3d_authoring_object* object,
    float distance);
/* Applies one material-region identity to the complete face selection as one
 * bounded metadata transaction.  This changes no topology and is useful for
 * authored material regions that share a common semantic surface. */
henka_result sandbox3d_authoring_object_set_selected_faces_material_region(
    sandbox3d_authoring_object* object,
    uint32_t material_region);
henka_result sandbox3d_authoring_object_extrude_selected_face(
    sandbox3d_authoring_object* object,
    float distance);
henka_result sandbox3d_authoring_object_inset_selected_face(
    sandbox3d_authoring_object* object,
    float factor);
/* Triangulates the selected simple planar polygon through the canonical
 * candidate mesh, evaluated render, bounds, physics, selection, and history
 * transaction. The source face identity remains the primary selected face. */
henka_result sandbox3d_authoring_object_triangulate_selected_face(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_bevel_selected_face(
    sandbox3d_authoring_object* object,
    float width);
/* Splits one compatible quad strip selected from the active quad face. Open
 * strips start at a boundary; closed strips may form a complete ring. The
 * normal source/render/bounds/physics/undo transaction owns publication. */
henka_result sandbox3d_authoring_object_preview_loop_cut_selected_face_at_factor(
    sandbox3d_authoring_object* object,
    float factor);
/* Splits a selected set of isolated quad faces at one shared factor. The
 * candidate remains in Preview until the normal commit/cancel path publishes
 * or discards it; duplicate, shared-vertex, non-isolated, and capacity-invalid
 * selections fail without changing the live object. */
henka_result sandbox3d_authoring_object_preview_loop_cut_selected_faces_at_factor(
    sandbox3d_authoring_object* object,
    float factor);
henka_result sandbox3d_authoring_object_preview_loop_cut_selected_face_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count);
/* Uses the selected-face route for an isolated quad and falls back to the
 * compatible quad-strip route when the selected quad has shared strip edges.
 * The candidate remains in Preview until the shared preview commit/cancel
 * path publishes or discards it. */
/* Splits the compatible quad strip traversed from the selected face with
 * uniformly spaced cuts. The candidate remains in Preview until the shared
 * preview commit/cancel path publishes or discards it. */
henka_result sandbox3d_authoring_object_preview_loop_cut_selected_quad_strip_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count);
/* Applies uniformly spaced cuts to a bounded selection of compatible quad
 * strips. Connected strips may share vertices, and compatible strips may
 * intersect through shared quad faces. Each selected face supplies one
 * deterministic strip start; canonical start-edge ordering makes the result
 * selection-order independent. The candidate remains in Preview until the
 * shared preview commit/cancel path publishes or discards it. */
henka_result sandbox3d_authoring_object_preview_loop_cut_selected_quad_strips_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count);
henka_result sandbox3d_authoring_object_loop_cut_selected_face_at_factor(
    sandbox3d_authoring_object* object,
    float factor);
henka_result sandbox3d_authoring_object_loop_cut_selected_faces_at_factor(
    sandbox3d_authoring_object* object,
    float factor);
henka_result sandbox3d_authoring_object_loop_cut_selected_face_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count);
henka_result sandbox3d_authoring_object_loop_cut_selected_quad_strip_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count);
henka_result sandbox3d_authoring_object_loop_cut_selected_quad_strips_multi(
    sandbox3d_authoring_object* object,
    size_t cut_count);
henka_result sandbox3d_authoring_object_loop_cut_selected_face(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_subdivide_selected_face(
    sandbox3d_authoring_object* object);
/* Pokes the selected simple planar polygon through the canonical candidate,
 * evaluated render, bounds, physics, selection, and history transaction. The
 * bounded operation adds one center vertex and a triangle fan. */
henka_result sandbox3d_authoring_object_poke_selected_face(
    sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_project_selected_face_uv(
    sandbox3d_authoring_object* object,
    henka_authoring_uv_projection_axis axis);
henka_result sandbox3d_authoring_object_pack_selected_face_uv(
    sandbox3d_authoring_object* object,
    float padding);
henka_result sandbox3d_authoring_object_save_source(
    const sandbox3d_authoring_object* object,
    const char* path);
/* Exports the current authored geometry through the production OBJ writer.
 * Unlike HAMS source persistence this does not change the object's canonical
 * source path, because OBJ cannot carry Henka's complete authoring metadata. */
henka_result sandbox3d_authoring_object_save_obj(
    const sandbox3d_authoring_object* object,
    const char* path);
henka_result sandbox3d_authoring_object_reload_source(
    sandbox3d_authoring_object* object,
    const char* path);
/* The manifest references immutable HAMS geometry and records committed
 * transforms, visibility, modifier recipe and paint. Version 5 also carries
 * the editable rig, optional binding and clip slots via the scene codec. */
henka_result sandbox3d_authoring_object_save_project(
    const sandbox3d_authoring_object* object,
    const char* project_path,
    const char* source_path);
/* Stage caller-provided settings with mesh, recipe, paint and scene state;
 * the immutable source generation is published before the project manifest.
 * source_path is a generation prefix. Read get_source_path for the actual
 * committed HAMS path; use save_source for explicit standalone exports. */
henka_result sandbox3d_authoring_object_save_project_with_metadata(
    const sandbox3d_authoring_object* object,
    const char* project_path,
    const char* source_path,
    henka_settings* settings);
/* Loads and validates the manifest and referenced authoring source
 * transactionally. The current scene representation is retained on failure. */
henka_result sandbox3d_authoring_object_load_project(
    sandbox3d_authoring_object* object,
    const char* project_path);
/* Optional validated material override joins the same staged scene commit. */
henka_result sandbox3d_authoring_object_load_project_with_material(
    sandbox3d_authoring_object* object,
    const char* project_path,
    const henka_material_asset* material_asset,
    const henka_material* material);
/* Legacy manifest path semantics are unchanged. The caller supplies the
 * known project material root; referenced native face slots are resolved
 * from that root before the staged geometry/scene commit. */
henka_result sandbox3d_authoring_object_load_project_with_material_root(
    sandbox3d_authoring_object* object, const char* project_path, const char* material_root,
    const henka_material_asset* material_asset, const henka_material* material);
const char* sandbox3d_authoring_object_get_source_path(
    const sandbox3d_authoring_object* object);
/* Binds the evaluated local bounds to an existing box collider.  The bridge
 * does not own the physics world or body; callers must unbind before either
 * is destroyed.  Modeling and source reload then update the collider as one
 * transaction with the scene render replacement. */
henka_result sandbox3d_authoring_object_bind_physics(
    sandbox3d_authoring_object* object,
    henka_physics_world* world,
    henka_physics_body_id body);
void sandbox3d_authoring_object_unbind_physics(sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_undo(sandbox3d_authoring_object* object);
henka_result sandbox3d_authoring_object_redo(sandbox3d_authoring_object* object);

#endif

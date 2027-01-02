#ifndef SANDBOX3D_OBJECT_DETAILS_TOOLS_H
#define SANDBOX3D_OBJECT_DETAILS_TOOLS_H

#include <stdbool.h>
#include <stddef.h>

#include <henka/assets.h>
#include <henka/result.h>
#include <henka/scene.h>
#include <henka/scene_document.h>

typedef enum sandbox3d_material_access
{
    SANDBOX3D_MATERIAL_ACCESS_NONE = 0,
    SANDBOX3D_MATERIAL_ACCESS_READ_ONLY,
    SANDBOX3D_MATERIAL_ACCESS_EDITABLE_INSTANCE
} sandbox3d_material_access;

#define SANDBOX3D_MATERIAL_HISTORY_CAPACITY 16U

typedef struct sandbox3d_material_editor_binding
{
    henka_entity entity;
    henka_material_instance* instance;
    henka_material_asset* asset;
    /* Storage for bindings created by the scene-aware editor bridge. The
     * pointer fields remain available for the existing Marker binding and
     * focused tests that provide their own stack-owned instance. */
    henka_material_instance owned_instance;
    henka_material_instance* undo_history;
    henka_material_instance* redo_history;
    size_t undo_count;
    size_t redo_count;
    bool valid;
} sandbox3d_material_editor_binding;

typedef struct sandbox3d_selected_material_view
{
    sandbox3d_material_access access;
    henka_material material;
    sandbox3d_material_editor_binding* editor_binding;
} sandbox3d_selected_material_view;

henka_result sandbox3d_resolve_selected_material(
    const henka_scene* scene,
    henka_entity entity,
    sandbox3d_material_editor_binding* bindings,
    size_t binding_count,
    sandbox3d_selected_material_view* out_view);

/* Creates or refreshes one bounded editor instance for the selected scene
 * entity. The scene's borrowed material-definition identity remains the
 * authority; an instance refresh is applied to the scene only after the
 * candidate is valid. A scene entity without a material definition is a
 * successful read-only/no-binding result. */
henka_result sandbox3d_prepare_material_editor_binding(
    henka_scene* scene,
    henka_entity entity,
    sandbox3d_material_editor_binding* bindings,
    size_t binding_count);

sandbox3d_material_editor_binding* sandbox3d_find_material_editor_binding(
    sandbox3d_material_editor_binding* bindings, size_t binding_count, henka_entity entity);
void sandbox3d_material_history_reset(sandbox3d_material_editor_binding* binding);

void sandbox3d_destroy_material_editor_bindings(
    sandbox3d_material_editor_binding* bindings,
    size_t binding_count);



typedef struct sandbox3d_object_details_prefab_state
{
    bool is_prefab_instance;
    bool can_create_prefab;
    bool can_apply_instance_edits;
    bool can_revert_to_prefab;
    bool can_unpack;
    bool can_destroy_instance;
    henka_scene_document_id instance_root_id;
    uint64_t source_id;
    uint64_t source_revision;
    char asset_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
} sandbox3d_object_details_prefab_state;

/* Resolves the Scene Document's canonical Prefab provenance into editor action
 * availability. Ordinary authored objects expose Create Prefab. Complete,
 * valid Prefab provenance exposes instance lifecycle actions. Partial or
 * contradictory provenance fails closed instead of presenting destructive
 * controls for an ambiguous object. */
henka_result sandbox3d_object_details_resolve_prefab_state(
    const henka_scene_document_object* object,
    sandbox3d_object_details_prefab_state* out_state);typedef struct sandbox3d_selected_material_display
{
    char material_slot[24];
    char name[64];
    char base_color[64];
    char metallic[24];
    char roughness[24];
    char normal_map[24];
    char emissive[64];
    char alpha_mode[24];
    char double_sided[16];
    char ior[24];
    char transmission[24];
    char mode[32];
} sandbox3d_selected_material_display;

henka_result sandbox3d_format_selected_material_view(
    const sandbox3d_selected_material_view* view,
    sandbox3d_selected_material_display* out_display);
#endif

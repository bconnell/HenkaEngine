#ifndef SANDBOX3D_ASSEMBLY_ROOT_RECIPE_H
#define SANDBOX3D_ASSEMBLY_ROOT_RECIPE_H
#include <henka/authoring_module_join.h>
#include <henka/persistence.h>
#include <henka/scene_document.h>

/* Pure active-root recipe contract. This is the assembly namespace within a
 * canonical root HMeta transaction, not a standalone project format.
 * Active admission stages exclusive evaluated root render/collider ownership
 * and child suppression for the exact supported pair contract.
 * Source operands retain their original authored visibility/collision/tools. */
typedef struct sandbox3d_assembly_root_recipe
{
    henka_scene_document_id root,first,second;
    unsigned int axis;
    float plane;
    henka_authoring_module_region_map* regions;
    size_t region_count;
} sandbox3d_assembly_root_recipe;

void sandbox3d_assembly_root_recipe_destroy(sandbox3d_assembly_root_recipe* recipe);
/* Write into an owned candidate metadata map; discard that candidate on
 * failure. Reader validates the complete assembly namespace independently
 * of other canonical metadata namespaces, and does not modify output on
 * failure. Decoded output owns the variable-length region list. */
henka_result sandbox3d_assembly_root_recipe_write(const sandbox3d_assembly_root_recipe* recipe,
    henka_settings* candidate);
henka_result sandbox3d_assembly_root_recipe_read(const henka_settings* metadata,
    sandbox3d_assembly_root_recipe* output);

/* Full canonical root HMeta candidate (version 9), based on the existing
 * ordinary metadata encoder with no independent root modifiers, rig, or
 * paint layered over derived geometry. Only the validating assembly projection
 * path admits version 9; ordinary generic metadata writing does not.
 * Reader requires exact whole-map re-encoding. */
henka_result sandbox3d_assembly_root_metadata_encode(const sandbox3d_assembly_root_recipe* recipe,
    henka_settings** output);
henka_result sandbox3d_assembly_root_metadata_read(const henka_settings* metadata,
    sandbox3d_assembly_root_recipe* output);

/* Recompute only from the authoritative saved Scene Document and confined
 * canonical source HAMS. Exact translation-only direct parentage; first
 * operand shares the root frame. Uniform authored static collision policy
 * (or all disabled); when enabled, root collider must be native triangles.
 * Raw saved source meshes only: rich source
 * metadata is not yet an admitted dependency. No render/physics/visibility
 * or file mutation. Initially NULL output becomes caller-owned on success.
 * verify_cache additionally requires the exact recipe to match its root
 * metadata namespace, and compares exact computed HAMS bytes against
 * the root's saved derived cache, not a second authoring source or digest.
 * Live unsaved edits must use a future staged live-owner evaluator. */
henka_result sandbox3d_assembly_root_evaluate_saved(
    const henka_scene_document* document,const char* project_root,
    const sandbox3d_assembly_root_recipe* recipe,bool verify_cache,
    henka_authoring_mesh** output);

/* Infer only one exact axis-aligned opposed interface from actual source
 * mesh extrema. Map every used source region deterministically; material
 * conflicts get unused destination IDs, not silent replacement. */
henka_result sandbox3d_assembly_infer_planar_join(
    const henka_scene_document* document,const char* project_root,
    henka_scene_document_id first,henka_scene_document_id second,
    unsigned int* out_axis,float* out_plane,henka_authoring_module_region_map** out_regions,size_t* out_count);

/* Make a disposable canonical new-root candidate from two saved top-level
 * leaf sources. Stable child IDs and every authored record except parent ID
 * are preserved. The supplied cache paths are proposed identities only;
 * this function never writes them. All outputs remain NULL on failure. */
henka_result sandbox3d_assembly_root_prepare_join(
    const henka_scene_document* document,const char* project_root,
    henka_scene_document_id first,henka_scene_document_id second,
    const char* root_name,const char* proposed_mesh_path,const char* proposed_metadata_path,
    unsigned int axis,float plane,const henka_authoring_module_region_map* regions,size_t region_count,
    henka_scene_document** out_document,henka_authoring_mesh** out_mesh,henka_settings** out_metadata);
/* Pure Detach candidate: preserve world positions and original child
 * authored intents, remove only the derived root record. No file deletion. */
henka_result sandbox3d_assembly_root_prepare_detach(
    const henka_scene_document* document,const char* project_root,
    const sandbox3d_assembly_root_recipe* recipe,henka_scene_document** out_document);

#endif

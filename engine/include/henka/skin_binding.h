#ifndef HENKA_SKIN_BINDING_H
#define HENKA_SKIN_BINDING_H

#include <henka/skeleton.h>
#include <henka/persistence.h>
#include <henka/authoring_mesh.h>

typedef struct henka_skin_binding henka_skin_binding;
typedef struct henka_skin_influence
{
    uint32_t bone;
    float weight;
} henka_skin_influence;

/* Read-only view: caller-owned input arrays are copied on set. Returned
 * views borrow the binding's storage until its next mutation or destruction. */
typedef struct henka_skin_weights
{
    size_t count;
    const henka_skin_influence* influences;
} henka_skin_weights;

typedef struct henka_skin_brush
{
    henka_vec3 center;
    float radius;
    float strength;
    float target;
    uint32_t bone;
} henka_skin_brush;

/* Owns a snapshot of the rest mesh and ordered skeleton. Creation assigns
 * up to max_influences nearest rest bone segments, with inverse squared
 * distance weights. Exact coincident segments share weight. Ties use
 * bone index. Later external topology or skeleton edits do not alter it. */
henka_result henka_skin_binding_create(const henka_authoring_mesh* source,
    const henka_skeleton* skeleton,size_t max_influences,henka_skin_binding** out);
void henka_skin_binding_destroy(henka_skin_binding* binding);
const henka_skeleton* henka_skin_binding_get_skeleton(const henka_skin_binding* binding);
const henka_authoring_mesh* henka_skin_binding_get_rest_mesh(const henka_skin_binding* binding);
/* Vertex IDs are stable logical IDs in the binding's rest mesh. Input
 * weights must be positive finite, unique valid bone indices; normalized
 * weights are returned in ascending bone order. Failure retains old weights. */
henka_result henka_skin_binding_set_weights(henka_skin_binding* binding,
    henka_authoring_vertex_id vertex,const henka_skin_weights* weights);
henka_result henka_skin_binding_get_weights(const henka_skin_binding* binding,
    henka_authoring_vertex_id vertex,henka_skin_weights* out);
/* Optional derived brush index. Budget is a caller-selected retained-byte
 * allowance, not an asset or painting limit. Zero releases the index.
 * The function returns actual retained bytes; allocation failure retains
 * a smaller index or exact direct scan. No authoritative state changes.
 * An upgrade can temporarily retain the previous index during allocation. */
size_t henka_skin_binding_get_spatial_index_bytes(const henka_skin_binding* binding);
size_t henka_skin_binding_set_spatial_budget(henka_skin_binding* binding,size_t budget);
/* Rest-space radial brush. Smoothstep falloff blends the selected bone
 * toward target [0,1] with strength [0,1]. Positive influences are retained
 * up to the actual rig membership; there is no fixed pruning quota.
 * Cannot remove a vertex's only influence
 * without another bone to absorb the released weight. Entire dab is atomic. */
henka_result henka_skin_binding_paint(henka_skin_binding* binding,
    const henka_skin_brush* brush,size_t* out_changed_vertices);
/* Explicit weight transaction. Begin reserves the history slot.
 * Each mutation reserves first-touch journal storage before publication.
 * Commit, cancel, undo and redo transfer owned rows without allocation.
 * No fixed step/byte ceiling or automatic eviction. A no-op retains redo;
 * direct mutation outside a transaction invalidates old history.
 * History is session-owned, never serialized. */
typedef struct henka_skin_weight_history_info
{
    size_t undo_steps;
    size_t redo_steps;
    /* Actual allocated delta storage; influence blocks are counted separately. */
    size_t payload_bytes;
    size_t metadata_bytes;
    /* Legacy field name: allocated first-touch journal bytes. */
    size_t pending_snapshot_bytes;
    /* Actual owned influence-block allocation bytes, including live,
     * committed history and pending snapshots, counted once per block. */
    size_t influence_block_bytes;
} henka_skin_weight_history_info;
henka_skin_weight_history_info henka_skin_binding_get_weight_history_info(const henka_skin_binding* binding);
/* Explicitly releases committed history, retaining current weights.
 * Refused during an active transaction. */
henka_result henka_skin_binding_clear_weight_history(henka_skin_binding* binding);
bool henka_skin_binding_weight_edit_active(const henka_skin_binding* binding);
bool henka_skin_binding_can_undo_weights(const henka_skin_binding* binding);
bool henka_skin_binding_can_redo_weights(const henka_skin_binding* binding);
henka_result henka_skin_binding_begin_weight_edit(henka_skin_binding* binding);
henka_result henka_skin_binding_commit_weight_edit(henka_skin_binding* binding);
henka_result henka_skin_binding_cancel_weight_edit(henka_skin_binding* binding);
henka_result henka_skin_binding_undo_weights(henka_skin_binding* binding);
henka_result henka_skin_binding_redo_weights(henka_skin_binding* binding);

/* CPU linear blend skinning from the immutable rest source, never from the
 * preceding pose. Topology, IDs, material regions and UVs are preserved;
 * normals/tangents are derived by the existing authoring evaluator.
 * A NULL pose returns an exact rest clone. Caller owns output on success. */
henka_result henka_skin_binding_evaluate(const henka_skin_binding* binding,
    const henka_skeleton_pose* pose,henka_authoring_mesh** out);

/* Weight section only. Scene metadata supplies the exact rest mesh and
 * skeleton independently. Write into fresh candidate settings. The reader
 * owns its copies and publishes only after validating every vertex row. */
henka_result henka_skin_binding_write_weights(const henka_skin_binding* binding,
    henka_settings* settings);
henka_result henka_skin_binding_read_weights(const henka_settings* settings,
    const henka_authoring_mesh* rest,const henka_skeleton* rig,henka_skin_binding** out);

/* Self-contained HSKN v1/v2 asset: exact rest HAMS mesh, rigid rig and
 * stable-ID influences. Save atomically publishes a complete file.
 * Load requires an empty output and assigns it only on success.
 * Paths are trusted caller-selected asset paths. */
henka_result henka_skin_binding_save_file(const henka_skin_binding* binding,const char* path);
henka_result henka_skin_binding_load_file(const char* path,henka_skin_binding** out);

#endif

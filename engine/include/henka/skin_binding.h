#ifndef HENKA_SKIN_BINDING_H
#define HENKA_SKIN_BINDING_H

#include <henka/skeleton.h>
#include <henka/authoring_mesh.h>

#define HENKA_SKIN_MAX_INFLUENCES 4U

typedef struct henka_skin_binding henka_skin_binding;
typedef struct henka_skin_weights
{
    size_t count;
    uint32_t bone[HENKA_SKIN_MAX_INFLUENCES];
    float weight[HENKA_SKIN_MAX_INFLUENCES];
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
/* Rest-space radial brush. Smoothstep falloff blends the selected bone
 * toward target [0,1] with strength [0,1]. At most four influences remain;
 * ties in pruning use bone index. Cannot remove a vertex's only influence
 * without another bone to absorb the released weight. Entire dab is atomic. */
henka_result henka_skin_binding_paint(henka_skin_binding* binding,
    const henka_skin_brush* brush,size_t* out_changed_vertices);
/* Explicit weight transaction. Begin reserves a complete before-state;
 * commit and cancel require no further allocation. Each committed edit
 * forms one undo step, regardless of dab count. A no-op retains redo.
 * History retains at most 16 snapshots and 8 MiB per binding (plus one
 * in-progress snapshot). A direct mutation outside an edit invalidates
 * old history. History is session-owned, never serialized. */
#define HENKA_SKIN_WEIGHT_HISTORY_MAX_STEPS 16U
#define HENKA_SKIN_WEIGHT_HISTORY_MAX_BYTES (8U*1024U*1024U)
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

/* Self-contained HSKN v1 asset: exact rest HAMS mesh, rigid rig and
 * stable-ID influences. Save atomically publishes a complete file.
 * Load requires an empty output and assigns it only on success.
 * Paths are trusted caller-selected asset paths. */
henka_result henka_skin_binding_save_file(const henka_skin_binding* binding,const char* path);
henka_result henka_skin_binding_load_file(const char* path,henka_skin_binding** out);

#endif

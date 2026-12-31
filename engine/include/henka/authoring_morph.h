#ifndef HENKA_AUTHORING_MORPH_H
#define HENKA_AUTHORING_MORPH_H

#include <henka/authoring_mesh.h>

typedef struct henka_authoring_morph_set henka_authoring_morph_set;
typedef uint64_t henka_authoring_morph_id;

typedef struct henka_authoring_morph_delta
{
    henka_authoring_vertex_id vertex_id;
    henka_vec3 offset;
} henka_authoring_morph_delta;

typedef struct henka_authoring_morph_target
{
    henka_authoring_morph_id id;
    const char* name;
    float minimum;
    float maximum;
    const henka_authoring_morph_delta* deltas;
    size_t delta_count;
} henka_authoring_morph_target;

typedef struct henka_authoring_morph_selection
{
    henka_authoring_morph_id id;
    float value;
} henka_authoring_morph_selection;

/* Owns a private immutable clone of the exact rest mesh. The output must
 * be empty; creation failure never changes it. */
henka_result henka_authoring_morph_set_create(
    const henka_authoring_mesh* rest, henka_authoring_morph_set** out);
void henka_authoring_morph_set_destroy(henka_authoring_morph_set* set);
const henka_authoring_mesh* henka_authoring_morph_set_get_rest(
    const henka_authoring_morph_set* set);
size_t henka_authoring_morph_set_get_target_count(
    const henka_authoring_morph_set* set);

/* Adds an independently authored, named sparse offset target. IDs must be
 * nonzero and unique, names unique, range finite and include neutral zero.
 * Every delta names a unique live logical vertex in the rest mesh. Name
 * and deltas are copied. Target order is canonical by stable ID. */
henka_result henka_authoring_morph_set_add_target(
    henka_authoring_morph_set* set, const henka_authoring_morph_target* target);
/* Capture positions from a sculpt on this rest mesh's logical topology.
 * Weight zero is rest and one reproduces the edited positions exactly.
 * Appearance and UVs always come from rest. Reject unchanged shapes,
 * changed connectivity and lossy offsets without changing the set. */
henka_result henka_authoring_morph_set_capture(
    henka_authoring_morph_set* set,henka_authoring_morph_id id,
    const char* name,const henka_authoring_mesh* edited);
/* Borrowed immutable data, valid until set mutation or destruction. */
henka_result henka_authoring_morph_set_get_target_at(
    const henka_authoring_morph_set* set, size_t index,
    henka_authoring_morph_target* out);

/* Evaluate from rest, never from the previous preview. Unspecified
 * selections are neutral. Unknown/duplicate IDs, out-of-range values and
 * nonrenderable candidate geometry are rejected. Canonical accumulation
 * order is independent of selection input order. Topology, stable IDs,
 * material bindings and UVs remain unchanged. Caller owns output only on
 * success; an already populated output is never overwritten. */
henka_result henka_authoring_morph_set_evaluate(
    const henka_authoring_morph_set* set,
    const henka_authoring_morph_selection* selections, size_t selection_count,
    henka_authoring_mesh** out);


/* Require exact rest positions and logical connectivity. Preserve the
 * supplied mesh appearance, UVs and live editing identity. */
henka_result henka_authoring_morph_set_evaluate_on(
    const henka_authoring_morph_set* set,const henka_authoring_mesh* base,
    const henka_authoring_morph_selection* selections,size_t selection_count,
    henka_authoring_mesh** out);

/* Self-contained versioned preset: exact native rest HAMS, ordered target
 * definitions and selected binary32 values. Save validates the complete
 * evaluated preset before atomic publication and never overwrites an existing
 * generation. Load publishes only after full validation; all three outputs
 * must be empty on entry. On success selections contains one value per
 * target in canonical ID order (omitted values become neutral). Free the
 * owned selection array with henka_free. Paths are trusted caller selections. */
henka_result henka_authoring_morph_preset_save_new(
    const henka_authoring_morph_set* set,
    const henka_authoring_morph_selection* selections, size_t selection_count,
    const char* path);
henka_result henka_authoring_morph_preset_load(
    const char* path, henka_authoring_morph_set** out_set,
    henka_authoring_morph_selection** out_selections, size_t* out_selection_count);

#endif

#ifndef HENKA_AUTHORING_MODULE_JOIN_H
#define HENKA_AUTHORING_MODULE_JOIN_H
#include <henka/authoring_mesh.h>

typedef struct henka_authoring_module_region_map
{
    uint32_t source_region,destination_region;
} henka_authoring_module_region_map;

/* Evaluates a closed two-module join without modifying either operand.
 * Coordinates are first-local; translate the second (no scale/rotation) to
 * the explicitly chosen first-local axis/plane. Both closed single-component
 * solids must occupy opposite half-spaces, and their full planar cap
 * boundaries must match exactly once translated. This is a matched-cap
 * operation, not arbitrary CSG. Explicit one-to-one region mapping admits
 * second-operand material paths, without overwriting first-used region
 * assignments. shared_default_material is a caller assertion of equivalent
 * instance/default material where the second uses slot zero. Translation must be exactly representable in native float positions. No guessed
 * tolerance, transform, connector, cap or material equivalence.
 *
 * The returned candidate retains first-lineage IDs except removed caps;
 * second's surviving components are assigned fresh IDs. Caller owns it; use
 * the same candidate for permanent publication or nondestructive display.
 * Retiring the second scene entity, editor history and modifier persistence
 * are separate caller transactions. Failure leaves both input meshes and
 * the initially NULL output unchanged. */
henka_result henka_authoring_mesh_evaluate_planar_module_join(
    const henka_authoring_mesh* first,const henka_authoring_mesh* second,
    henka_vec3 second_translation,unsigned int axis,float plane,
    const henka_authoring_module_region_map* region_map,size_t region_count,
    bool shared_default_material,henka_authoring_mesh** out_mesh);

#endif

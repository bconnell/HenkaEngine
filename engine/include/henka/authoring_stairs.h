#ifndef HENKA_AUTHORING_STAIRS_H
#define HENKA_AUTHORING_STAIRS_H

#include <henka/authoring_mesh.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One continuous closed straight stair solid, ascending along +Z from
 * local floor Y=0. Width and the per-step rise/run are in meters. The
 * footprint is centered on X/Z; overall rise/run is step_count times
 * the corresponding per-step dimension. */
typedef struct henka_authoring_stairs_desc
{
    float width;
    float rise;
    float run;
    size_t step_count;
    uint32_t material_region;
} henka_authoring_stairs_desc;

henka_authoring_stairs_desc henka_authoring_stairs_desc_default(void);
/* Checked exact topology and coordinate admission, without allocation. */
henka_result henka_authoring_stairs_requirements(const henka_authoring_stairs_desc* desc,
    henka_authoring_mesh_desc* out_reserve);
/* Derives checked physical reserves from the requested topology. On
 * failure no mesh is published. The caller owns a successful editable
 * mesh through henka_authoring_mesh_destroy. */
henka_result henka_authoring_mesh_create_stairs(
    const henka_authoring_stairs_desc* desc, henka_authoring_mesh** out_mesh);

#ifdef __cplusplus
}
#endif
#endif

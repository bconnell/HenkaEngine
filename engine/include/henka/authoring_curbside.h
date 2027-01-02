#ifndef HENKA_AUTHORING_CURBSIDE_H
#define HENKA_AUTHORING_CURBSIDE_H

#include <henka/authoring_mesh.h>

/* A straight road-side construction module in metres. Local +Z is the
 * travel/assembly direction; the road lies on -X and the raised walkway on
 * +X. Ground/road level is Y=0. The curb top meets the walk at curb_height;
 * sidewalk_rise is the signed change in elevation across the walk width.
 * All other dimensions must be finite and strictly positive. The far edge
 * of the walk must remain above road level. This is geometry, not a claim
 * of compliance with any jurisdiction's civil-engineering standards. */
typedef struct henka_authoring_curbside_desc
{
    float length;
    float road_width;
    float curb_width;
    float sidewalk_width;
    float curb_height;
    float foundation_depth;
    float sidewalk_rise;
} henka_authoring_curbside_desc;

typedef enum henka_authoring_curbside_region
{
    HENKA_CURBSIDE_REGION_ROAD = 0,
    HENKA_CURBSIDE_REGION_CURB = 1,
    HENKA_CURBSIDE_REGION_SIDEWALK = 2,
    HENKA_CURBSIDE_REGION_FOUNDATION = 3
} henka_authoring_curbside_region;

/* A fixed-complexity cross-section, not a tessellation limit. Additional
 * caller reserve is retained for manual downstream modeling. */
henka_authoring_mesh_desc henka_authoring_curbside_requirements(void);
/* Connectors on the base of the curb, at the two nominal end planes.
 * Matching descriptors can be placed end-to-end by aligning the anchors.
 * Adjacent meshes remain independent solids; no implicit welding occurs. */
henka_result henka_authoring_curbside_connectors(
    const henka_authoring_curbside_desc* section, henka_vec3* out_start,
    henka_vec3* out_end);
/* A single closed, shared-edge editable solid, with separate material
 * regions for the pavement, curb, walkway and exposed foundation. Per-corner
 * UVs measure local metres; cap charts are planar. Region IDs are not asset
 * paths: users assign actual materials by the normal region editor.
 * The caller owns a successfully created mesh; failure publishes NULL. */
henka_result henka_authoring_mesh_create_curbside(
    const henka_authoring_mesh_desc* capacity,
    const henka_authoring_curbside_desc* section,
    henka_authoring_mesh** out_mesh);

#endif

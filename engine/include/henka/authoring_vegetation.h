#ifndef HENKA_AUTHORING_VEGETATION_H
#define HENKA_AUTHORING_VEGETATION_H

#include <stdint.h>
#include <henka/authoring_mesh.h>

typedef struct henka_authoring_tree_desc
{
    float height;
    float trunk_radius;
    float crown_radius;
    size_t branches;
    size_t radial_segments;
    uint32_t seed;
} henka_authoring_tree_desc;

typedef struct henka_authoring_grass_desc
{
    float height;
    float blade_width;
    float spread_radius;
    size_t blades;
    uint32_t seed;
} henka_authoring_grass_desc;

/* Seeded baked editable geometry. The tree contains closed trunk/branch
 * shells (region 0) and low-poly crown lobes (region 1). Shells may intersect;
 * they are not Boolean-unioned. The grass contains closed bent blade shells
 * (region 0). No texture, shader, wind, collision or live recipe is assumed.
 * Tree requires branches >= 1 and radial_segments >= 4; grass blades >= 1.
 * Exact topology and scratch sizes are checked before construction. Supplied
 * mesh capacity, representability, allocation and geometric validity govern
 * admission, rather than a fixed branch/segment/blade count ceiling.
 * On failure no partially generated mesh is returned. */
henka_result henka_authoring_mesh_create_tree(
    const henka_authoring_mesh_desc* capacity,
    const henka_authoring_tree_desc* tree,
    henka_authoring_mesh** out_mesh);
henka_result henka_authoring_mesh_create_grass(
    const henka_authoring_mesh_desc* capacity,
    const henka_authoring_grass_desc* grass,
    henka_authoring_mesh** out_mesh);

#endif

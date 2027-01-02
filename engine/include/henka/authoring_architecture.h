#ifndef HENKA_AUTHORING_ARCHITECTURE_H
#define HENKA_AUTHORING_ARCHITECTURE_H

#include <henka/authoring_mesh.h>

/* Architectural wall coordinates are metres. The module anchor is at the
 * left floor endpoint (x=0, y=0, z=0); its other connection is at x=length.
 * Thickness is centred on the local Z plane. Adjacent straight modules
 * connect by translating the next module by the preceding length. */
typedef enum henka_authoring_wall_opening
{
    HENKA_AUTHORING_WALL_SOLID = 0,
    HENKA_AUTHORING_WALL_DOORWAY,
    HENKA_AUTHORING_WALL_WINDOW
} henka_authoring_wall_opening;

typedef struct henka_authoring_wall_desc
{
    float length;
    float height;
    float thickness;
    henka_authoring_wall_opening opening;
    float opening_left;
    float opening_width;
    float opening_bottom;
    float opening_height;
} henka_authoring_wall_desc;

typedef enum henka_authoring_wall_region
{
    HENKA_AUTHORING_WALL_REGION_FRONT = 0,
    HENKA_AUTHORING_WALL_REGION_BACK,
    HENKA_AUTHORING_WALL_REGION_OUTER_EDGE,
    HENKA_AUTHORING_WALL_REGION_REVEAL
} henka_authoring_wall_region;

/* All opening dimensions must be zero for a solid wall. A doorway starts
 * at floor level; a window has a positive sill height. Interior opening
 * sides, header and (for a window) sill must leave positive wall margins.
 * Invalid/unrepresentable geometry resets the requirements and fails. */
henka_result henka_authoring_wall_requirements(
    const henka_authoring_wall_desc* wall, henka_authoring_mesh_desc* out);

/* Produces one closed, shared-vertex editable wall without overlapping
 * internal box faces. Through-openings remain actual holes in the
 * evaluated/collision mesh. UV coordinates follow metre-space charts.
 * Named regions distinguish the two wall surfaces, outside edges and
 * opening reveals; material slots remain the caller's assignment.
 * On failure out_mesh is NULL and no owner survives. */
henka_result henka_authoring_mesh_create_wall(
    const henka_authoring_mesh_desc* capacity,
    const henka_authoring_wall_desc* wall,
    henka_authoring_mesh** out_mesh);

#endif

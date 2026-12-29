#ifndef SANDBOX3D_MODELING_OPERATOR_H
#define SANDBOX3D_MODELING_OPERATOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "object_authoring_tools.h"

#define SANDBOX3D_MODELING_OPERATOR_NUMERIC_CAPACITY 32U

typedef enum sandbox3d_modeling_operator_kind
{
    SANDBOX3D_MODELING_OPERATOR_NONE = 0,
    SANDBOX3D_MODELING_OPERATOR_MOVE,
    SANDBOX3D_MODELING_OPERATOR_PROPORTIONAL_MOVE,
    /* Transactionally relaxes selected vertices toward their topological
     * neighbor average through Preview/Cancel/Apply. */
    SANDBOX3D_MODELING_OPERATOR_SMOOTH_VERTICES,
    SANDBOX3D_MODELING_OPERATOR_ADD_LOOSE_VERTEX,
    SANDBOX3D_MODELING_OPERATOR_ADD_LOOSE_EDGE,
    /* Transactional rotate/scale of the current component selection through
     * the shared candidate Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_TRANSFORM,
    SANDBOX3D_MODELING_OPERATOR_EDGE_SLIDE,
    /* Transactionally splits one, a contiguous same-face boundary chain, a
     * bounded batch of independent boundary chains, or a bounded
     * pairwise-disjoint selection of face-backed boundary or interior edges at
     * a factor in (0,1) through the shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_SPLIT_EDGE,
    SANDBOX3D_MODELING_OPERATOR_BEVEL,
    /* Extrusion of selected vertices, one selected face, or one or more
     * pairwise-disjoint loose edges. Loose components use the explicit
     * operator axis; connected surface components use their authoring-mesh
     * normal contract. */
    SANDBOX3D_MODELING_OPERATOR_EXTRUDE,
    /* Surface-connected extrusion of one open boundary edge, a contiguous
     * boundary-edge chain, a compatible closed interior edge cycle, including
     * a cycle enclosing a unique smaller connected face region, a complete
     * closed interior edge fan, or a bounded batch of independent chains. */
    SANDBOX3D_MODELING_OPERATOR_EDGE_EXTRUDE,
    /* Transactionally connects two non-adjacent selected vertices on one
     * compatible face through the shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_CONNECT,
    /* Transactionally triangulates one or a bounded vertex-disjoint selected
     * planar face selection through the shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_TRIANGULATE,
    /* Transactionally insets one or a bounded disconnected or full-edge-
     * connected face selection through the shared Preview/Cancel/Apply
     * session. */
    SANDBOX3D_MODELING_OPERATOR_INSET,
    /* Transactionally moves one or a bounded vertex-disjoint face selection
     * along evaluated normals through the shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_FACE_NORMAL,
    /* Transactionally reverses one selected face winding through the shared
     * Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_FLIP_FACE,
    /* Transactionally removes the selected faces while preserving at least
     * one renderable face through the shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_DELETE_FACES,
    /* Transactionally removes one selected face-backed edge and its incident
     * faces, or a bounded pairwise-disjoint set of face-backed edges or
     * standalone wire edges, through the shared Preview/Cancel/Apply session.
     * Mixed edge domains and overlapping face-backed selections are rejected. */
    SANDBOX3D_MODELING_OPERATOR_DELETE_EDGE,
    /* Transactionally dissolves one or a bounded pairwise-disjoint selection
     * of compatible interior edges through the shared Preview/Cancel/Apply
     * session. */
    SANDBOX3D_MODELING_OPERATOR_DISSOLVE_EDGE,
    /* Transactionally flips one compatible interior triangle edge through the
     * shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_FLIP_EDGE,
    /* Transactionally dissolves one or more selected vertices through the
     * shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_DISSOLVE_VERTICES,
    /* Transactionally removes one or more selected vertices through the
     * shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_DELETE_VERTICES,
    /* Transactionally duplicates one or more pairwise-compatible selected
     * surface vertices and assigns the lowest logical incident face to each
     * duplicate through the shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_RIP_VERTEX_FACE,
    /* Transactionally merges selected vertices at their center through the
     * shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_MERGE_VERTICES_CENTER,
    /* Transactionally merges selected vertices at the active vertex through
     * the shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_MERGE_VERTICES_ACTIVE,
    /* Transactionally merges selected vertices within the configured distance
     * through the shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_MERGE_VERTICES_DISTANCE,
    /* Transactionally subdivides one or a bounded face selection through the
     * shared Preview/Cancel/Apply session. Complete shared edges are supported;
     * vertex-only contact remains rejected. */
    SANDBOX3D_MODELING_OPERATOR_SUBDIVIDE,
    /* Transactionally adds center vertices and triangle fans to one or a
     * bounded selection of simple planar faces through the shared
     * Preview/Cancel/Apply session. Complete shared edges are supported;
     * vertex-only contact remains rejected. */
    SANDBOX3D_MODELING_OPERATOR_POKE,
    /* Transactional bridge of two compatible boundary edges, two compatible
     * equal-length boundary-edge chains, or a bounded batch of chain pairs. */
    SANDBOX3D_MODELING_OPERATOR_EDGE_BRIDGE,
    /* Transactionally fills one or more independent selected closed boundary
     * edge loops through the shared Preview/Cancel/Apply session. */
    SANDBOX3D_MODELING_OPERATOR_FILL_BOUNDARY_LOOP,
    /* Transactional projection of one selected face onto a principal plane. */
    SANDBOX3D_MODELING_OPERATOR_UV_PROJECT,
    /* Transactional packing of one selected face into the padded unit square. */
    SANDBOX3D_MODELING_OPERATOR_UV_PACK,
    /* Transactional uniform scale of one selected face's UVs about the origin. */
    SANDBOX3D_MODELING_OPERATOR_UV_TRANSFORM,
    /* Transactional uniform scale of the UV island containing one selected face. */
    SANDBOX3D_MODELING_OPERATOR_UV_ISLAND_TRANSFORM,
    /* Transactional packing of the UV island containing one selected face. */
    SANDBOX3D_MODELING_OPERATOR_UV_ISLAND_PACK,
    /* Transactional packing of every UV island in the authoring mesh. */
    SANDBOX3D_MODELING_OPERATOR_UV_PACK_ALL,
    /* Transactional dominant-axis unwrap of connected planar UV islands. */
    SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_PLANAR,
    /* Transactional cylindrical unwrap of the selected mesh around the
     * configured operator axis. */
    SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_CYLINDRICAL,
    /* Transactional spherical unwrap of the selected mesh around the
     * configured operator axis. */
    SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_SPHERICAL,
    /* Transactionally toggles the explicit seam state of selected edges. */
    SANDBOX3D_MODELING_OPERATOR_UV_SEAM_TOGGLE,
    SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_AUTO,
    SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_HARMONIC,
    SANDBOX3D_MODELING_OPERATOR_UV_COMPONENT_MOVE
} sandbox3d_modeling_operator_kind;

typedef enum sandbox3d_modeling_operator_state
{
    SANDBOX3D_MODELING_OPERATOR_STATE_IDLE = 0,
    SANDBOX3D_MODELING_OPERATOR_STATE_BEGIN,
    SANDBOX3D_MODELING_OPERATOR_STATE_PREVIEW
} sandbox3d_modeling_operator_state;

typedef enum sandbox3d_modeling_operator_axis
{
    SANDBOX3D_MODELING_OPERATOR_AXIS_NONE = 0,
    SANDBOX3D_MODELING_OPERATOR_AXIS_X,
    SANDBOX3D_MODELING_OPERATOR_AXIS_Y,
    SANDBOX3D_MODELING_OPERATOR_AXIS_Z
} sandbox3d_modeling_operator_axis;

typedef enum sandbox3d_component_gesture_tool
{
    SANDBOX3D_COMPONENT_GESTURE_NONE = 0,
    SANDBOX3D_COMPONENT_GESTURE_MOVE,
    SANDBOX3D_COMPONENT_GESTURE_ROTATE,
    SANDBOX3D_COMPONENT_GESTURE_SCALE
} sandbox3d_component_gesture_tool;

/* Coordinates one bounded direct-modeling transaction.  The authoritative
 * source stays in the authoring bridge; this session owns only its captured
 * source snapshot and selection snapshot while a candidate is previewed. */
typedef struct sandbox3d_modeling_operator_session
{
    bool active;
    sandbox3d_modeling_operator_state state;
    sandbox3d_modeling_operator_kind kind;
    sandbox3d_modeling_operator_axis axis;
    sandbox3d_authoring_object* object;
    sandbox3d_authoring_selection_mode selection_mode;
    uint32_t active_component_id;
    uint32_t* selection_ids;
    size_t selection_count;
    size_t selection_capacity;
    henka_authoring_mesh* source_snapshot;
    float amount;
    size_t preview_rebuild_count;
    henka_vec3 transform_scale;
    henka_vec3 transform_axis;
    float transform_radians;
    sandbox3d_authoring_pivot_mode transform_pivot_mode;
    sandbox3d_authoring_orientation_mode transform_orientation_mode;
    bool transform_configured;
    sandbox3d_component_gesture_tool gesture_tool;
    henka_vec3 gesture_pivot;
    henka_quat gesture_basis;
    uint64_t gesture_revision;
    bool uv_affine_configured;
    bool uv_component_configured;
    bool uv_component_edge;
    bool uv_component_split;
    size_t uv_component_corner;
    henka_vec2 uv_component_offset;
    henka_vec2 uv_affine_scale;
    henka_vec2 uv_affine_pivot;
    henka_vec2 uv_affine_translation;
    float uv_affine_radians;
    size_t proportional_ring_count;
    henka_vec3 loose_vertex_position;
    henka_vec2 loose_vertex_uv;
    uint32_t loose_vertex_material_region;
    henka_authoring_vertex_id loose_edge_first;
    henka_authoring_vertex_id loose_edge_second;
    bool loose_edge_hard;
    bool loose_configured;
    henka_authoring_edge_id split_first_edge;
    henka_authoring_edge_id split_second_edge;
    henka_authoring_vertex_id* split_vertex_ids;
    henka_authoring_edge_id* split_first_edges;
    henka_authoring_edge_id* split_second_edges;
    size_t split_result_count;
    bool split_configured;
    henka_authoring_face_id* inset_result_faces;
    size_t inset_result_count;
    henka_authoring_face_id* extrude_result_faces;
    size_t extrude_result_face_count;
    henka_authoring_face_id* bevel_result_faces;
    size_t bevel_result_count;
    henka_authoring_vertex_id* bevel_result_vertices;
    size_t bevel_result_vertex_count;
    henka_authoring_vertex_id* subdivide_result_vertices;
    size_t subdivide_result_count;
    henka_authoring_face_id* fill_result_faces;
    size_t fill_result_count;
    uint32_t created_component_id;
    bool numeric_active;
    char numeric_text[SANDBOX3D_MODELING_OPERATOR_NUMERIC_CAPACITY];
    size_t numeric_length;
} sandbox3d_modeling_operator_session;

void sandbox3d_modeling_operator_reset(
    sandbox3d_modeling_operator_session* session);
henka_result sandbox3d_modeling_operator_begin(
    sandbox3d_modeling_operator_session* session,
    sandbox3d_authoring_object* object,
    sandbox3d_modeling_operator_kind kind);
henka_result sandbox3d_modeling_operator_begin_component_gesture(
    sandbox3d_modeling_operator_session* session,
    sandbox3d_authoring_object* object,
    sandbox3d_component_gesture_tool tool,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode);
henka_result sandbox3d_modeling_operator_set_axis(
    sandbox3d_modeling_operator_session* session,
    sandbox3d_modeling_operator_axis axis);
henka_result sandbox3d_modeling_operator_set_proportional_ring_count(
    sandbox3d_modeling_operator_session* session,
    size_t ring_count);
henka_result sandbox3d_modeling_operator_set_loose_vertex(
    sandbox3d_modeling_operator_session* session,
    henka_vec3 position,
    henka_vec2 uv,
    uint32_t material_region);
henka_result sandbox3d_modeling_operator_set_loose_edge(
    sandbox3d_modeling_operator_session* session,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    bool hard);
henka_result sandbox3d_modeling_operator_set_transform(
    sandbox3d_modeling_operator_session* session,
    henka_vec3 scale,
    henka_vec3 axis,
    float radians,
    sandbox3d_authoring_pivot_mode pivot_mode,
    sandbox3d_authoring_orientation_mode orientation_mode);
/* Configure an exact affine preview before the first preview build. */
henka_result sandbox3d_modeling_operator_set_uv_affine(
    sandbox3d_modeling_operator_session* session,
    henka_vec2 scale, float radians, henka_vec2 pivot, henka_vec2 translation);
henka_result sandbox3d_modeling_operator_set_uv_component(
    sandbox3d_modeling_operator_session* session,size_t corner,
    bool edge,bool split,henka_vec2 offset);
henka_result sandbox3d_modeling_operator_numeric_begin(
    sandbox3d_modeling_operator_session* session);
henka_result sandbox3d_modeling_operator_numeric_append(
    sandbox3d_modeling_operator_session* session,
    const char* text,
    size_t text_size);
henka_result sandbox3d_modeling_operator_numeric_backspace(
    sandbox3d_modeling_operator_session* session);
henka_result sandbox3d_modeling_operator_numeric_commit(
    sandbox3d_modeling_operator_session* session);
const char* sandbox3d_modeling_operator_get_numeric_text(
    const sandbox3d_modeling_operator_session* session);
henka_result sandbox3d_modeling_operator_preview(
    sandbox3d_modeling_operator_session* session,
    float delta,
    bool snap_active,
    bool fine_active);
henka_result sandbox3d_modeling_operator_commit(
    sandbox3d_modeling_operator_session* session);
uint32_t sandbox3d_modeling_operator_get_created_component_id(
    const sandbox3d_modeling_operator_session* session);
henka_result sandbox3d_modeling_operator_cancel(
    sandbox3d_modeling_operator_session* session);

#endif

#ifndef HENKA_MODEL_H
#define HENKA_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/math.h>
#include <henka/result.h>
#include <henka/scene.h>

typedef struct henka_engine henka_engine;
typedef struct henka_mesh henka_mesh;

typedef struct henka_model_vertex
{
    henka_vec3 position;
    henka_vec3 normal;
    henka_vec2 uv;
    henka_vec2 uv1;
    bool uv1_valid;
    henka_vec4 color;
    /* Optional imported tangent frame. w is the handedness sign. */
    henka_vec4 tangent;
    bool tangent_valid;
    /* Editable authoring metadata carried through evaluated mesh upload. */
    uint32_t material_region;
} henka_model_vertex;

typedef struct henka_model_material_source
{
    /* Scalar values use the same authoritative material model as scenes. */
    henka_material material;
    char* name;
    /* Source-relative image URIs; GPU texture ownership stays with the asset manager. */
    char* base_color_uri;
    char* normal_uri;
    char* metallic_roughness_uri;
    char* occlusion_uri;
    char* emissive_uri;
    char* transmission_uri;
    char* thickness_uri;
    unsigned char* base_color_embedded_data;
    size_t base_color_embedded_size;
    unsigned char* normal_embedded_data;
    size_t normal_embedded_size;
    unsigned char* metallic_roughness_embedded_data;
    size_t metallic_roughness_embedded_size;
    unsigned char* occlusion_embedded_data;
    size_t occlusion_embedded_size;
    unsigned char* emissive_embedded_data;
    size_t emissive_embedded_size;
    unsigned char* transmission_embedded_data;
    size_t transmission_embedded_size;
    unsigned char* thickness_embedded_data;
    size_t thickness_embedded_size;
} henka_model_material_source;

typedef struct henka_model_scene_primitive
{
    henka_model_vertex* vertices;
    uint32_t vertex_count;
    uint32_t* indices;
    uint32_t index_count;
    uint32_t mesh_index;
    int material_index;
    /* True when the source explicitly supplies vertex color; absent glTF
     * attributes retain neutral white. This is independent of material. */
    bool has_vertex_colors;
} henka_model_scene_primitive;

typedef struct henka_model_scene_node
{
    char* name;
    int parent_index;
    int mesh_index;
    int camera_index;
    int light_index;
    henka_transform local_transform;
    henka_transform world_transform;
    henka_mat4 local_matrix;
    henka_mat4 world_matrix;
} henka_model_scene_node;

typedef struct henka_model_scene_camera
{
    char* name;
    henka_camera camera;
} henka_model_scene_camera;

typedef enum henka_model_scene_light_type
{
    HENKA_MODEL_SCENE_LIGHT_POINT = 0,
    HENKA_MODEL_SCENE_LIGHT_SPOT,
    HENKA_MODEL_SCENE_LIGHT_DIRECTIONAL
} henka_model_scene_light_type;

typedef struct henka_model_scene_light
{
    char* name;
    henka_model_scene_light_type type;
    henka_vec3 color;
    float intensity;
    float range;
    float inner_cone_cosine;
    float outer_cone_cosine;
} henka_model_scene_light;

/* Owned arrays are allocated by the loaders and released by destroy.
 * Zero-initialize before first load; do not shallow-copy ownership. */
typedef struct henka_model_scene_data
{
    henka_model_scene_primitive* primitives;
    size_t primitive_count;
    henka_model_material_source* materials;
    bool* material_present;
    size_t material_count;
    size_t material_capacity;
    henka_model_scene_node* nodes;
    size_t node_count;
    henka_model_scene_camera* cameras;
    size_t camera_count;
    henka_model_scene_light* lights;
    size_t light_count;
    size_t scene_count;
    size_t active_scene_index;
    size_t* scene_root_offsets;
    size_t* scene_root_counts;
    int* scene_root_nodes;
    size_t scene_root_node_count;
} henka_model_scene_data;

typedef struct henka_model_data
{
    henka_model_vertex* vertices;
    uint32_t vertex_count;
    uint32_t* indices;
    uint32_t index_count;
    bool has_material;
    henka_model_material_source material_source;
    /* Opt in to base-color multiplication by the uploaded vertex colors.
     * Zero-initialize manually constructed model descriptors; loaders set
     * this only for explicit source attributes. */
    bool has_vertex_colors;
} henka_model_data;

/* Optional OBJ authoring provenance. One sparse span per original planar,
 * strictly convex polygon whose validated draw triangulation is exactly a
 * winding-preserving boundary fan. Offsets refer to the unchanged triangle
 * index stream, not a second copy of vertex geometry. Other source n-gons
 * stay triangulated and increment triangulated_polygon_count. No grouping
 * is inferred from unrelated triangle records. */
typedef struct henka_obj_polygon_span
{
    uint32_t first_index;
    uint32_t index_count;
} henka_obj_polygon_span;
typedef struct henka_obj_polygon_provenance
{
    henka_obj_polygon_span* polygons;
    size_t polygon_count;
    size_t triangulated_polygon_count;
} henka_obj_polygon_provenance;

/*
 * Loaders require a zero-initialized destination before its first load. A
 * later successful load replaces the owned destination data; a failed load
 * leaves the previous destination data unchanged.
 */
/* OBJ loading enforces bounded source, record, output, numeric, and renderer-count limits. */
henka_result henka_model_data_load_obj(const char* path, henka_model_data* out_model);
henka_result henka_model_data_load_obj_from_memory(const char* source, const char* label, henka_model_data* out_model);

/* Opt-in, renderer-identical import. Both destinations must be zero-initialized;
 * success replaces both owned values, failure preserves both. */
henka_result henka_model_data_load_obj_with_provenance(
    const char* path, henka_model_data* out_model, henka_obj_polygon_provenance* out_provenance);
henka_result henka_model_data_load_obj_from_memory_with_provenance(
    const char* source, const char* label, henka_model_data* out_model,
    henka_obj_polygon_provenance* out_provenance);
void henka_obj_polygon_provenance_destroy(henka_obj_polygon_provenance* provenance);
/* Revalidate a known source span and return original boundary vertex indices
 * in the cyclic order whose native fan reproduces the renderer triangles.
 * NULL indices with zero capacity queries the count only. Failure does not
 * publish any corner indices. */
henka_result henka_obj_polygon_corner_indices(
    const henka_model_data* model, henka_obj_polygon_span polygon,
    uint32_t* out_indices, size_t capacity, size_t* out_count);
/* glTF 2.0 and GLB loading support bounded triangle primitives and core vertex attributes. */
henka_result henka_model_data_load_gltf(const char* path, henka_model_data* out_model);
henka_result henka_model_data_load_gltf_from_memory(
    const void* data,
    size_t data_size,
    const char* label,
    henka_model_data* out_model);
henka_result henka_model_scene_data_load_gltf(const char* path, henka_model_scene_data* out_scene);
henka_result henka_model_scene_data_load_gltf_from_memory(
    const void* data,
    size_t data_size,
    const char* label,
    henka_model_scene_data* out_scene);
/* Select one of the validated glTF scenes before runtime instantiation. */
henka_result henka_model_scene_data_set_active_scene(
    henka_model_scene_data* scene,
    size_t scene_index);
void henka_model_scene_data_destroy(henka_model_scene_data* scene);
void henka_model_data_destroy(henka_model_data* model);
/* Mesh creation requires an initialized empty output slot and assigns it only
 * after a successful upload. A non-empty slot is rejected and preserved. */
henka_result henka_mesh_create_from_model_data(henka_engine* engine, const henka_model_data* model, henka_mesh** out_mesh);
henka_result henka_mesh_create_from_obj(henka_engine* engine, const char* path, henka_mesh** out_mesh);
henka_result henka_mesh_create_from_gltf(henka_engine* engine, const char* path, henka_mesh** out_mesh);

#endif

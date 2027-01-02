/* Verify authored quaternion rotation and equivalent matrix import through
 * the public scene loader, including dependent child placement and rollback. */
#include <henka/model.h>
#include <henka/memory.h>

#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

static bool close_value(float actual, float expected)
{
    return isfinite(actual) && fabsf(actual - expected) < 0.0001f;
}

static void write_u32(unsigned char* out, uint32_t value)
{
    for (size_t byte = 0U; byte < 4U; ++byte)
        out[byte] = (unsigned char)(value >> (byte * 8U));
}

int main(void)
{
    static const char trs[] =
        "{\"asset\":{\"version\":\"2.0\"},\"nodes\":["
        "{\"rotation\":[0,0,0.7071067811865476,0.7071067811865476],"
        "\"translation\":[4,5,6],\"children\":[1]},"
        "{\"translation\":[2,0,0]},{\"rotation\":[0,0,0,1]}],"
        "\"scenes\":[{\"nodes\":[0,2]}],\"scene\":0}";
    static const char matrix[] =
        "{\"asset\":{\"version\":\"2.0\"},\"nodes\":["
        "{\"matrix\":[0,1,0,0,-1,0,0,0,0,0,1,0,4,5,6,1],\"children\":[1]},"
        "{\"translation\":[2,0,0]},{\"rotation\":[0,0,0,1]}],"
        "\"scenes\":[{\"nodes\":[0,2]}],\"scene\":0}";
    static const char zero_rotation[] =
        "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"rotation\":[0,0,0,0]}],"
        "\"scenes\":[{\"nodes\":[0]}]}";
    static const char short_rotation[] =
        "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"rotation\":[0,0,1]}],"
        "\"scenes\":[{\"nodes\":[0]}]}";
    const char* const invalid[] = {zero_rotation, short_rotation};
    const size_t before = henka_memory_get_allocation_count();
    henka_model_scene_data scene = {0}, reference = {0}, binary = {0};
    unsigned char glb[20U + ((sizeof(trs) - 1U + 3U) & ~3U)];
    int failures = 0;

    CHECK(henka_model_scene_data_load_gltf_from_memory(
        trs, strlen(trs), "trs.gltf", &scene) == HENKA_SUCCESS);
    CHECK(henka_model_scene_data_load_gltf_from_memory(
        matrix, strlen(matrix), "matrix.gltf", &reference) == HENKA_SUCCESS);
    /* Construct the same valid JSON-only GLB container, with LE lengths
     * and space padding, without depending on a renderer or exporter. */
    memcpy(glb, "glTF", 4U);
    write_u32(glb + 4U, 2U);
    write_u32(glb + 8U, (uint32_t)sizeof(glb));
    write_u32(glb + 12U, (uint32_t)(sizeof(glb) - 20U));
    write_u32(glb + 16U, 0x4e4f534aU);
    memset(glb + 20U, ' ', sizeof(glb) - 20U);
    memcpy(glb + 20U, trs, sizeof(trs) - 1U);
    CHECK(henka_model_scene_data_load_gltf_from_memory(
        glb, sizeof(glb), "trs.glb", &binary) == HENKA_SUCCESS);
    CHECK(scene.node_count == 3U && reference.node_count == 3U && binary.node_count == 3U);
    if (failures != 0) goto done;

    CHECK(close_value(scene.nodes[0].local_transform.rotation.z, 0.70710678f));
    CHECK(close_value(scene.nodes[0].local_transform.rotation.w, 0.70710678f));
    CHECK(close_value(scene.nodes[1].local_transform.rotation.w, 1.0f)); /* absent */
    CHECK(close_value(scene.nodes[2].local_transform.rotation.w, 1.0f)); /* explicit */
    CHECK(scene.nodes[1].parent_index == 0);
    CHECK(close_value(scene.nodes[1].world_matrix.m[12], 4.0f));
    CHECK(close_value(scene.nodes[1].world_matrix.m[13], 7.0f));
    CHECK(close_value(scene.nodes[1].world_matrix.m[14], 6.0f));
    CHECK(close_value(scene.nodes[1].world_transform.position.x, 4.0f));
    CHECK(close_value(scene.nodes[1].world_transform.position.y, 7.0f));
    CHECK(close_value(scene.nodes[1].world_transform.position.z, 6.0f));
    for (size_t node = 0U; node < scene.node_count; ++node)
    {
        for (size_t entry = 0U; entry < 16U; ++entry)
        {
            CHECK(close_value(scene.nodes[node].local_matrix.m[entry],
                reference.nodes[node].local_matrix.m[entry]));
            CHECK(close_value(scene.nodes[node].world_matrix.m[entry],
                reference.nodes[node].world_matrix.m[entry]));
            CHECK(close_value(binary.nodes[node].local_matrix.m[entry],
                reference.nodes[node].local_matrix.m[entry]));
            CHECK(close_value(binary.nodes[node].world_matrix.m[entry],
                reference.nodes[node].world_matrix.m[entry]));
        }
    }

    /* Invalid authored rotations must leave an already loaded scene intact. */
    for (size_t index = 0U; index < sizeof(invalid) / sizeof(invalid[0]); ++index)
    {
        henka_model_scene_data prior_scene;
        henka_model_scene_node prior_nodes[3];
        memcpy(&prior_scene, &scene, sizeof(prior_scene));
        memcpy(prior_nodes, scene.nodes, sizeof(prior_nodes));
        const size_t live = henka_memory_get_allocation_count();
        const henka_result result = henka_model_scene_data_load_gltf_from_memory(
            invalid[index], strlen(invalid[index]), "invalid-rotation.gltf", &scene);
        CHECK(result != HENKA_SUCCESS);
        if (result == HENKA_SUCCESS) goto done;
        CHECK(memcmp(&prior_scene, &scene, sizeof(prior_scene)) == 0);
        if (scene.nodes != prior_scene.nodes || scene.node_count != 3U) goto done;
        CHECK(memcmp(prior_nodes, scene.nodes, sizeof(prior_nodes)) == 0);
        CHECK(henka_memory_get_allocation_count() == live);
    }
    printf("glTF TRS and matrix child world: (%.6f, %.6f, %.6f) / (%.6f, %.6f, %.6f)\n",
        scene.nodes[1].world_matrix.m[12], scene.nodes[1].world_matrix.m[13], scene.nodes[1].world_matrix.m[14],
        reference.nodes[1].world_matrix.m[12], reference.nodes[1].world_matrix.m[13], reference.nodes[1].world_matrix.m[14]);

done:
    henka_model_scene_data_destroy(&binary);
    henka_model_scene_data_destroy(&reference);
    henka_model_scene_data_destroy(&scene);
    CHECK(henka_memory_get_allocation_count() == before);
    return failures != 0;
}

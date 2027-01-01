#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "test_suite.h"

#include <errno.h>
#include <float.h>
#include <stdio.h>
#include <string.h>
#if !defined(_WIN32)
#include <unistd.h>
#endif

#include <henka/assets.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/prefab.h>

#include "../engine/src/core/checked.h"
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/henka_internal.h"
#include "../engine/src/scene/local_light_collection.h"
#include "../examples/sandbox3d/asset_browser_tools.h"

#if defined(HENKA_WITH_KTX2_TRANSCODER)
#include <ktx.h>
#include <stdlib.h>
#endif

static bool henka_test_write_file(
    const char* path,
    const void* data,
    size_t size)
{
    FILE* file = NULL;
    bool success;

    if (path == NULL || (data == NULL && size > 0U)) return false;
#if defined(_WIN32)
    if (fopen_s(&file, path, "wb") != 0) file = NULL;
#else
    file = fopen(path, "wb");
#endif
    if (file == NULL) return false;
    success = fwrite(data, 1U, size, file) == size;
    if (fclose(file) != 0) success = false;
    return success;
}

static bool henka_test_file_is_absent(const char* path)
{
    FILE* file = NULL;
    int open_result;

    if (path == NULL) return false;
#if defined(_WIN32)
    open_result = fopen_s(&file, path, "rb");
#else
    file = fopen(path, "rb");
    open_result = file == NULL ? errno : 0;
#endif
    if (file != NULL)
    {
        fclose(file);
        return false;
    }
    return open_result == ENOENT;
}

static void henka_test_prefab_asset_manager_registration(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "prefab-manager-registration.hprefab";
    const char* file_path = "build/test_tmp/prefab-manager-registration.hprefab";
    henka_scene* source = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab* managed = NULL;
    henka_prefab* managed_again = NULL;
    henka_prefab* preserved_output;
    henka_asset_manager* manager = NULL;
    henka_engine engine;
    henka_shader inline_shader;
    henka_asset_metadata metadata;
    henka_entity root;

    memset(&engine, 0, sizeof(engine));
    memset(&inline_shader, 0, sizeof(inline_shader));
    engine.asset_base_path = (char*)project_root;
    manager = henka_calloc(1U, sizeof(*manager));
    HENKA_TEST_ASSERT(manager != NULL);
    manager->engine = &engine;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    root = henka_scene_create_entity_named(source, "Manager Prefab Root");
    HENKA_TEST_ASSERT(root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_set_asset_path(
        prefab, relative_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_save_file(
        prefab, NULL, project_root, relative_path) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_assets_load_prefab_asset(
        manager, relative_path, &inline_shader, &managed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(managed != NULL);
    preserved_output = managed;
    HENKA_TEST_ASSERT(henka_assets_load_prefab_asset(
        manager, "missing-prefab.hprefab", &inline_shader,
        &preserved_output) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(preserved_output == managed);
    preserved_output = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_prefab_asset(
        manager, "missing-prefab.hprefab", &inline_shader,
        &preserved_output) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(preserved_output == NULL);
    HENKA_TEST_ASSERT(henka_assets_load_prefab_asset(
        manager, "./prefab-manager-registration.hprefab", &inline_shader,
        &managed_again) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(managed_again == managed);
    HENKA_TEST_ASSERT(henka_assets_get_prefab_metadata(
        manager, managed, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.type == HENKA_ASSET_TYPE_PREFAB);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback);
    HENKA_TEST_ASSERT(!metadata.reload_supported);
    HENKA_TEST_ASSERT(strcmp(metadata.source_path, relative_path) == 0);
    HENKA_TEST_ASSERT(strcmp(metadata.display_name,
        "prefab-manager-registration.hprefab") == 0);
    HENKA_TEST_ASSERT(henka_assets_get_prefab_metadata_for_path(
        manager, relative_path, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_get_metadata_count(manager) == 1U);
    HENKA_TEST_ASSERT(henka_assets_get_metadata_at_index(
        manager, 0U, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.type == HENKA_ASSET_TYPE_PREFAB);
    HENKA_TEST_ASSERT(strcmp(henka_assets_get_type_label(
        HENKA_ASSET_TYPE_PREFAB), "Prefab") == 0);

    remove(file_path);
    henka_asset_manager_destroy(manager);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(source);
}

static void henka_test_prefab_asset_manager_reload(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "prefab-manager-reload.hprefab";
    const char* file_path = "build/test_tmp/prefab-manager-reload.hprefab";
    const char* malformed = "not a prefab";
    henka_scene* initial_source = NULL;
    henka_scene* replacement_source = NULL;
    henka_scene* target = NULL;
    henka_prefab* initial_prefab = NULL;
    henka_prefab* replacement_prefab = NULL;
    henka_prefab* managed = NULL;
    henka_prefab* reloaded = NULL;
    henka_prefab_instance* instance = NULL;
    henka_asset_manager* manager = NULL;
    henka_engine engine;
    henka_shader inline_shader;
    henka_entity initial_root;
    henka_entity replacement_root;
    henka_entity target_root = HENKA_INVALID_ENTITY;
    henka_scene_object_info info;
    henka_asset_metadata metadata;
    henka_prefab_source_id source_id_before = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_prefab_source_id source_id_after = HENKA_INVALID_PREFAB_SOURCE_ID;
    uint64_t revision_before_failure;

    memset(&engine, 0, sizeof(engine));
    memset(&inline_shader, 0, sizeof(inline_shader));
    engine.asset_base_path = (char*)project_root;
    manager = henka_calloc(1U, sizeof(*manager));
    HENKA_TEST_ASSERT(manager != NULL);
    manager->engine = &engine;

    HENKA_TEST_ASSERT(henka_scene_create(&initial_source) == HENKA_SUCCESS);
    initial_root = henka_scene_create_entity_named(
        initial_source, "Initial Managed Prefab Root");
    HENKA_TEST_ASSERT(initial_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        initial_source, initial_root, &initial_prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_set_asset_path(
        initial_prefab, relative_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_save_file(
        initial_prefab, NULL, project_root, relative_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_load_prefab_asset(
        manager, relative_path, &inline_shader, &managed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(managed != NULL);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(managed) == 1U);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        managed, 0U, &source_id_before) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        managed, target, henka_transform_identity(), &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &target_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_info(
        target, target_root, &info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(info.name, "Initial Managed Prefab Root") == 0);

    HENKA_TEST_ASSERT(henka_scene_create(&replacement_source) == HENKA_SUCCESS);
    replacement_root = henka_scene_create_entity_named(
        replacement_source, "Reloaded Managed Prefab Root");
    HENKA_TEST_ASSERT(replacement_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        replacement_source, replacement_root, &replacement_prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_set_asset_path(
        replacement_prefab, relative_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        replacement_prefab, replacement_source, replacement_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(replacement_prefab) == 2U);
    HENKA_TEST_ASSERT(henka_prefab_save_file(
        replacement_prefab, NULL, project_root, relative_path) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_assets_reload_prefab_asset(
        manager, relative_path, &inline_shader, &reloaded) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded == managed);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(managed) == 2U);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        managed, 0U, &source_id_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(source_id_after == source_id_before);
    HENKA_TEST_ASSERT(henka_assets_get_prefab_metadata(
        manager, managed, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback);
    HENKA_TEST_ASSERT(metadata.reload_supported);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_info(
        target, target_root, &info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(info.name, "Reloaded Managed Prefab Root") == 0);

    HENKA_TEST_ASSERT(henka_test_write_file(
        file_path, malformed, strlen(malformed)));
    revision_before_failure = henka_prefab_get_revision(managed);
    reloaded = NULL;
    HENKA_TEST_ASSERT(henka_assets_reload_prefab_asset(
        manager, relative_path, &inline_shader, &reloaded) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded == NULL);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(managed) == revision_before_failure);
    HENKA_TEST_ASSERT(henka_scene_get_entity_info(
        target, target_root, &info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(info.name, "Reloaded Managed Prefab Root") == 0);

    HENKA_TEST_ASSERT(henka_prefab_save_file(
        replacement_prefab, NULL, project_root, relative_path) == HENKA_SUCCESS);
    remove(file_path);
    henka_prefab_instance_destroy(instance);
    henka_scene_destroy(target);
    henka_asset_manager_destroy(manager);
    henka_prefab_destroy(initial_prefab);
    henka_prefab_destroy(replacement_prefab);
    henka_scene_destroy(initial_source);
    henka_scene_destroy(replacement_source);
}

static void henka_test_material_load_does_not_populate_mesh_cache(void)
{
    static const char* material_only_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    const char* path = "build/test_tmp/material-only.gltf";
#if defined(_WIN32)
    const char* alias_path = "BUILD\\TEST_TMP\\MATERIAL-ONLY.GLTF";
#else
    const char* alias_path = "build\\test_tmp\\.\\material-only.gltf";
#endif
    henka_asset_manager manager;
    henka_engine engine;
    henka_material_asset* asset = NULL;
    henka_material_asset* reloaded_asset = NULL;
    const henka_material_asset* path_asset = NULL;
    henka_shader shader;
    henka_asset_metadata metadata;
    henka_result result;

    memset(&manager, 0, sizeof(manager));
    memset(&engine, 0, sizeof(engine));
    memset(&shader, 0, sizeof(shader));
    engine.asset_base_path = "";
    manager.engine = &engine;
    HENKA_TEST_ASSERT(henka_test_write_file(
        path,
        material_only_gltf,
        strlen(material_only_gltf)));

    result = henka_assets_load_gltf_material_asset(
        &manager,
        path,
        &shader,
        &asset);
    HENKA_TEST_ASSERT(result == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(asset != NULL);
    HENKA_TEST_ASSERT(manager.mesh_count == 0U);
    HENKA_TEST_ASSERT(manager.material_count == 1U);

    memset(&metadata, 0x5a, sizeof(metadata));
    HENKA_TEST_ASSERT(henka_assets_get_material_metadata_for_path(
        &manager,
        alias_path,
        &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.type == HENKA_ASSET_TYPE_MATERIAL);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(strcmp(
        metadata.source_path,
        "build/test_tmp/material-only.gltf") == 0);

    memset(&metadata, 0x5a, sizeof(metadata));
    HENKA_TEST_ASSERT(henka_assets_get_material_metadata_for_path(
        &manager,
        "build/test_tmp/missing-material.gltf",
        &metadata) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(metadata.source_path == NULL);

    path_asset = (const henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_for_path(
        &manager,
        alias_path,
        &path_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(path_asset == asset);
#if !defined(_WIN32)
    path_asset = (const henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_for_path(
        &manager,"BUILD\\TEST_TMP\\MATERIAL-ONLY.GLTF",&path_asset) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(path_asset == NULL && manager.material_count == 1U);
#endif

    path_asset = (const henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_for_path(
        &manager,
        "build/test_tmp/missing-material.gltf",
        &path_asset) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(path_asset == NULL);

    result = henka_assets_reload_gltf_material_asset(
        &manager,
        path,
        &reloaded_asset);
    HENKA_TEST_ASSERT(result == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_asset == asset);
    HENKA_TEST_ASSERT(manager.mesh_count == 0U);

    if (asset != NULL)
    {
        henka_free(asset->display_name);
        henka_free(asset->source_path);
        henka_free(asset->key);
        henka_free(asset);
    }
    henka_free(manager.material_entries);
}

static void henka_test_runtime_material_cannot_reload_matching_gltf_path(void)
{
    static const char* empty_mesh_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    const char* path = "build/test_tmp/runtime-material-reload.gltf";
    henka_asset_manager manager;
    henka_engine engine;
    henka_shader shader;
    henka_asset_shader_entry shader_entry;
    henka_material authored_material;
    henka_material_asset* asset = NULL;
    henka_material_asset* reloaded_asset = NULL;
    henka_material_asset* gltf_reloaded_asset = NULL;
    henka_material_asset* gltf_loaded_asset = NULL;
    henka_result load_result = HENKA_ERROR_UNKNOWN;
    henka_result reload_result = HENKA_ERROR_UNKNOWN;
    henka_result gltf_reload_result = HENKA_ERROR_UNKNOWN;
    henka_result gltf_load_result = HENKA_ERROR_UNKNOWN;
    bool fixture_written = false;
    bool loaded = false;
    bool reload_rejected = false;
    bool explicit_gltf_reload_rejected = false;
    bool gltf_identity_collision_rejected = false;
    bool material_preserved = false;
    bool metadata_preserved = false;
    const size_t allocation_count_before = henka_memory_get_allocation_count();

    memset(&manager, 0, sizeof(manager));
    memset(&engine, 0, sizeof(engine));
    memset(&shader, 0, sizeof(shader));
    memset(&shader_entry, 0, sizeof(shader_entry));
    engine.asset_base_path = "";
    manager.engine = &engine;
    shader_entry.shader = &shader;
    manager.shader_entries = &shader_entry;
    manager.shader_count = 1U;
    manager.shader_capacity = 1U;
    authored_material = henka_material_default();
    authored_material.shader = &shader;
    authored_material.base_color.x = 0.271f;
    authored_material.metallic = 0.83f;
    authored_material.roughness = 0.19f;

    fixture_written = henka_test_write_file(
        path, empty_mesh_gltf, strlen(empty_mesh_gltf));
    if (fixture_written)
    {
        load_result = henka_assets_adopt_runtime_material(
            &manager, path, &authored_material, &asset);
        loaded = load_result == HENKA_SUCCESS && asset != NULL;
    }
    if (loaded)
    {
        reload_result = henka_assets_reload_material_asset(
            &manager, asset, &reloaded_asset);
        reload_rejected = reload_result == HENKA_ERROR_ASSET_SOURCE &&
            reloaded_asset == NULL;
        gltf_reload_result = henka_assets_reload_gltf_material_asset(
            &manager, path, &gltf_reloaded_asset);
        explicit_gltf_reload_rejected =
            gltf_reload_result == HENKA_ERROR_ASSET_SOURCE &&
            gltf_reloaded_asset == NULL;
        gltf_load_result = henka_assets_load_gltf_material_asset(
            &manager, path, &shader, &gltf_loaded_asset);
        gltf_identity_collision_rejected =
            gltf_load_result == HENKA_ERROR_INVALID_ARGUMENT &&
            gltf_loaded_asset == NULL;
        material_preserved = asset->material.shader == &shader &&
            asset->material.base_color.x == 0.271f &&
            asset->material.metallic == 0.83f &&
            asset->material.roughness == 0.19f && asset->revision == 1U;
        metadata_preserved = !asset->metadata.reload_supported &&
            asset->metadata.source_path != NULL &&
            strcmp(asset->metadata.source_path, path) == 0;
    }

    if (manager.material_count > 0U && manager.material_entries != NULL &&
        manager.material_entries[0] != NULL)
    {
        henka_free(manager.material_entries[0]->key);
        henka_free(manager.material_entries[0]->source_path);
        henka_free(manager.material_entries[0]->display_name);
        henka_free(manager.material_entries[0]->owned_runtime_name);
        henka_free(manager.material_entries[0]);
    }
    henka_free(manager.material_entries);
    if (fixture_written) (void)remove(path);

    HENKA_TEST_ASSERT(loaded);
    HENKA_TEST_ASSERT(reload_rejected && explicit_gltf_reload_rejected &&
        gltf_identity_collision_rejected);
    HENKA_TEST_ASSERT(material_preserved);
    HENKA_TEST_ASSERT(metadata_preserved);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocation_count_before);
}

static bool henka_test_append_file(const char* path, const void* data, size_t size)
{
    FILE* file = NULL;
    bool success;

    if (path == NULL || (data == NULL && size > 0U)) return false;
#if defined(_WIN32)
    if (fopen_s(&file, path, "ab") != 0) file = NULL;
#else
    file = fopen(path, "ab");
#endif
    if (file == NULL) return false;
    success = fwrite(data, 1U, size, file) == size;
    if (fclose(file) != 0) success = false;
    return success;
}

static void henka_test_native_material_file_authority_and_reload(void)
{
    static const char* material_path = "build/test_tmp/native-material-authority.material";
    static const char* tiny_float_path = "build/test_tmp/native-material-tiny-float.material";
    static const char* oversized_path = "build/test_tmp/native-material-oversized.material";
    static const char* embedded_nul_path = "build/test_tmp/native-material-embedded-nul.material";
    static const unsigned char embedded_nul_suffix[] =
    {
        0U, 'i', 'g', 'n', 'o', 'r', 'e', 'd', '=', '1'
    };
    static const char* legacy_path = "build/test_tmp/native-material-legacy.material";
    static const char* malformed_text = "not a Henka material document\n";
#if defined(_WIN32)
    static const char* alias_path = "BUILD\\TEST_TMP\\NATIVE-MATERIAL-AUTHORITY.MATERIAL";
#else
    static const char* alias_path = "build\\test_tmp\\.\\native-material-authority.material";
#endif
    henka_engine engine;
    henka_asset_manager* manager = NULL;
    henka_shader shader;
    henka_material authored = henka_material_default();
    henka_material loaded;
    henka_material tiny_float_authored = henka_material_default();
    henka_material tiny_float_loaded = henka_material_default();
    henka_material instance_material;
    henka_material_instance instance;
    henka_material_asset* asset = NULL;
    henka_material_asset* alias_asset = NULL;
    henka_material_asset* legacy_asset = NULL;
    henka_material_asset* tiny_float_asset = NULL;
    henka_material_asset* reloaded = NULL;
    henka_material_asset* preserved_output;
    henka_asset_metadata metadata;
    unsigned char* oversized = NULL;
    bool saved = false;
    bool loaded_ok = false;
    bool tiny_float_round_trip = false;
    bool values_round_trip = false;
    bool metadata_ok = false;
    bool canonical_identity = false;
    bool legacy_version_accepted = false;
    bool output_slot_preserved = false;
    bool reload_stable = false;
    bool instance_override_preserved = false;
    bool malformed_reload_transactional = false;
    bool malformed_integer_rejected = false;
    bool malformed_boolean_rejected = false;
    bool malformed_version_rejected = false;
    bool unsupported_version_rejected = false;
    bool oversized_rejected = false;
    bool embedded_nul_load_rejected = false;
    bool embedded_nul_reload_transactional = false;
    bool traversal_rejected = false;
    bool revision_exhaustion_rejected = false;

    memset(&engine, 0, sizeof(engine));
    memset(&shader, 0, sizeof(shader));
    memset(&instance, 0, sizeof(instance));
    engine.asset_base_path = "";
    manager = henka_calloc(1U, sizeof(*manager));
    if (manager != NULL) manager->engine = &engine;

    authored.shader = &shader;
    authored.base_color = (henka_vec4){0.13f, 0.27f, 0.51f, 0.91f};
    authored.emissive_color = (henka_vec3){0.02f, 0.04f, 0.08f};
    authored.metallic = 0.83f;
    authored.roughness = 0.19f;
    authored.specular_factor = 0.37f;
    authored.specular_color = (henka_vec3){0.72f, 0.61f, 0.49f};
    authored.ior = 1.47f;
    authored.transmission = 0.23f;
    authored.thickness = 0.64f;
    authored.attenuation_distance = 3.2f;
    authored.attenuation_color = (henka_vec3){0.81f, 0.66f, 0.42f};
    authored.subsurface = 0.18f;
    authored.subsurface_color = (henka_vec3){0.93f, 0.51f, 0.31f};
    authored.normal_scale = 0.74f;
    authored.occlusion_strength = 0.68f;
    authored.emissive_strength = 1.7f;
    authored.clearcoat = 0.29f;
    authored.clearcoat_roughness = 0.43f;
    authored.alpha_cutoff = 0.38f;
    authored.sheen_color = (henka_vec3){0.11f, 0.21f, 0.31f};
    authored.sheen_roughness = 0.57f;
    authored.base_color_uv_set = 1U;
    authored.normal_uv_set = 1U;
    authored.metallic_roughness_uv_set = 1U;
    authored.occlusion_uv_set = 1U;
    authored.emissive_uv_set = 1U;
    authored.transmission_uv_set = 1U;
    authored.thickness_uv_set = 1U;
    authored.use_texture = false;
    authored.use_lighting = true;
    authored.depth_test = false;
    authored.double_sided = true;
    authored.cast_shadows = false;
    authored.receive_shadows = false;

    if (manager != NULL && henka_material_validate(&authored) == HENKA_SUCCESS)
    {
        saved = henka_assets_save_native_material_file(
            manager, ".", material_path, &authored) == HENKA_SUCCESS;
    }
    if (saved)
    {
        loaded_ok = henka_assets_load_native_material_asset(
            manager, ".", material_path, &authored, &asset) == HENKA_SUCCESS && asset != NULL;
    }
    tiny_float_authored.shader = &shader;
    tiny_float_authored.attenuation_distance = 1.0e-7f;
    if (manager != NULL && henka_material_validate(&tiny_float_authored) == HENKA_SUCCESS &&
        henka_assets_save_native_material_file(
            manager, ".", tiny_float_path, &tiny_float_authored) == HENKA_SUCCESS &&
        henka_assets_load_native_material_asset(
            manager, ".", tiny_float_path, &tiny_float_authored, &tiny_float_asset) == HENKA_SUCCESS &&
        tiny_float_asset != NULL &&
        henka_assets_get_material_asset_material(
            tiny_float_asset, &tiny_float_loaded) == HENKA_SUCCESS)
    {
        tiny_float_round_trip =
            tiny_float_loaded.attenuation_distance == tiny_float_authored.attenuation_distance;
    }
    if (loaded_ok)
    {
        if (henka_assets_get_material_asset_material(asset, &loaded) == HENKA_SUCCESS)
        {
#define MATERIAL_FIELD_EQ(field) (loaded.field == authored.field)
            values_round_trip = loaded.shader == &shader &&
                MATERIAL_FIELD_EQ(type) && MATERIAL_FIELD_EQ(base_color.x) &&
                MATERIAL_FIELD_EQ(base_color.y) && MATERIAL_FIELD_EQ(base_color.z) &&
                MATERIAL_FIELD_EQ(base_color.w) && MATERIAL_FIELD_EQ(emissive_color.x) &&
                MATERIAL_FIELD_EQ(emissive_color.y) && MATERIAL_FIELD_EQ(emissive_color.z) &&
                MATERIAL_FIELD_EQ(metallic) && MATERIAL_FIELD_EQ(roughness) &&
                MATERIAL_FIELD_EQ(specular_factor) && MATERIAL_FIELD_EQ(specular_color.x) &&
                MATERIAL_FIELD_EQ(specular_color.y) && MATERIAL_FIELD_EQ(specular_color.z) &&
                MATERIAL_FIELD_EQ(ior) && MATERIAL_FIELD_EQ(transmission) &&
                MATERIAL_FIELD_EQ(thickness) && MATERIAL_FIELD_EQ(attenuation_distance) &&
                MATERIAL_FIELD_EQ(attenuation_color.x) && MATERIAL_FIELD_EQ(attenuation_color.y) &&
                MATERIAL_FIELD_EQ(attenuation_color.z) && MATERIAL_FIELD_EQ(subsurface) &&
                MATERIAL_FIELD_EQ(subsurface_color.x) && MATERIAL_FIELD_EQ(subsurface_color.y) &&
                MATERIAL_FIELD_EQ(subsurface_color.z) && MATERIAL_FIELD_EQ(normal_scale) &&
                MATERIAL_FIELD_EQ(occlusion_strength) && MATERIAL_FIELD_EQ(emissive_strength) &&
                MATERIAL_FIELD_EQ(clearcoat) && MATERIAL_FIELD_EQ(clearcoat_roughness) &&
                MATERIAL_FIELD_EQ(alpha_cutoff) && MATERIAL_FIELD_EQ(sheen_color.x) &&
                MATERIAL_FIELD_EQ(sheen_color.y) && MATERIAL_FIELD_EQ(sheen_color.z) &&
                MATERIAL_FIELD_EQ(sheen_roughness) &&
                MATERIAL_FIELD_EQ(base_color_uv_set) && MATERIAL_FIELD_EQ(normal_uv_set) &&
                MATERIAL_FIELD_EQ(metallic_roughness_uv_set) &&
                MATERIAL_FIELD_EQ(occlusion_uv_set) && MATERIAL_FIELD_EQ(emissive_uv_set) &&
                MATERIAL_FIELD_EQ(transmission_uv_set) && MATERIAL_FIELD_EQ(thickness_uv_set) &&
                MATERIAL_FIELD_EQ(use_texture) && MATERIAL_FIELD_EQ(use_lighting) &&
                MATERIAL_FIELD_EQ(depth_test) && MATERIAL_FIELD_EQ(double_sided) &&
                MATERIAL_FIELD_EQ(cast_shadows) && MATERIAL_FIELD_EQ(receive_shadows) &&
                !loaded.terrain_layers_enabled;
#undef MATERIAL_FIELD_EQ
        }
        metadata_ok = henka_assets_get_material_metadata(
            manager, asset, &metadata) == HENKA_SUCCESS &&
            metadata.type == HENKA_ASSET_TYPE_MATERIAL && metadata.loaded &&
            !metadata.fallback && metadata.reload_supported && metadata.source_path != NULL &&
            strcmp(metadata.source_path, material_path) == 0;
        canonical_identity = henka_assets_load_native_material_asset(
            manager, ".", alias_path, &authored, &alias_asset) == HENKA_SUCCESS &&
            alias_asset == asset;
        {
            henka_settings* legacy_settings = NULL;
            henka_material legacy_material = {0};
            if (henka_settings_create(&legacy_settings) == HENKA_SUCCESS &&
                henka_settings_load_file(legacy_settings, material_path) == HENKA_SUCCESS &&
                henka_settings_has_key(legacy_settings, "material.file_version") &&
                henka_settings_remove(legacy_settings, "material.file_version") == HENKA_SUCCESS &&
                henka_settings_save_file(legacy_settings, legacy_path) == HENKA_SUCCESS &&
                henka_assets_load_native_material_asset(
                    manager, ".", legacy_path, &authored, &legacy_asset) == HENKA_SUCCESS &&
                henka_assets_get_material_asset_material(
                    legacy_asset, &legacy_material) == HENKA_SUCCESS)
            {
                legacy_version_accepted = legacy_material.shader == &shader &&
                    legacy_material.base_color.y == authored.base_color.y &&
                    legacy_material.roughness == authored.roughness;
            }
            henka_settings_destroy(legacy_settings);
        }
        if (henka_assets_save_native_material_file(
                manager, ".", embedded_nul_path, &authored) == HENKA_SUCCESS &&
            henka_test_append_file(
                embedded_nul_path, embedded_nul_suffix, sizeof(embedded_nul_suffix)))
        {
            henka_material_asset* nul_asset = NULL;
            const size_t material_count_before = manager->material_count;
            embedded_nul_load_rejected = henka_assets_load_native_material_asset(
                    manager, ".", embedded_nul_path, &authored, &nul_asset) ==
                    HENKA_ERROR_ASSET_SOURCE &&
                nul_asset == NULL && manager->material_count == material_count_before;
        }
        if (henka_test_append_file(
                material_path, embedded_nul_suffix, sizeof(embedded_nul_suffix)))
        {
            const uint64_t revision_before = asset->revision;
            const henka_material material_before = asset->material;
            henka_material_asset* nul_reload = (henka_material_asset*)1;
            const henka_result nul_result = henka_assets_reload_native_material_asset(
                manager, material_path, &nul_reload);
            embedded_nul_reload_transactional =
                nul_result == HENKA_ERROR_ASSET_SOURCE &&
                nul_reload == NULL && asset->revision == revision_before &&
                asset->material.shader == material_before.shader &&
                asset->material.base_color.y == material_before.base_color.y &&
                asset->material.roughness == material_before.roughness;
        }
        if (henka_assets_save_native_material_file(
                manager, ".", material_path, &authored) != HENKA_SUCCESS)
        {
            embedded_nul_reload_transactional = false;
        }
        preserved_output = (henka_material_asset*)1;
        output_slot_preserved = henka_assets_load_native_material_asset(
            manager, ".", "build/test_tmp/other.material", &authored,
            &preserved_output) == HENKA_ERROR_INVALID_ARGUMENT &&
            preserved_output == (henka_material_asset*)1;
        if (henka_assets_create_material_instance(asset, &instance) == HENKA_SUCCESS &&
            henka_assets_material_instance_set_vec4(
                &instance,
                HENKA_MATERIAL_INSTANCE_BASE_COLOR,
                (henka_vec4){0.92f, 0.81f, 0.73f, 0.64f}) == HENKA_SUCCESS)
        {
            authored.roughness = 0.42f;
            authored.base_color.y = 0.34f;
        }
        authored.base_color.y = 0.34f;
        if (henka_assets_save_native_material_file(
                manager, ".", material_path, &authored) == HENKA_SUCCESS &&
            henka_assets_reload_native_material_asset(
                manager, material_path, &reloaded) == HENKA_SUCCESS)
        {
            reload_stable = reloaded == asset && asset->revision == 2U &&
                henka_assets_get_material_asset_material(asset, &loaded) == HENKA_SUCCESS &&
                loaded.base_color.y == 0.34f && loaded.roughness == 0.42f;
        if (reload_stable &&
                henka_assets_refresh_material_instance(&instance) == HENKA_SUCCESS &&
                henka_assets_get_material_instance_material(&instance, &instance_material) == HENKA_SUCCESS)
            {
                instance_override_preserved = instance.definition_revision == asset->revision &&
                    instance_material.base_color.x == 0.92f &&
                    instance_material.base_color.y == 0.81f &&
                    instance_material.base_color.z == 0.73f &&
                    instance_material.base_color.w == 0.64f &&
                    instance_material.roughness == 0.42f;
            }
        }
        {
            static const char* malformed_keys[] =
            {
                "material.file_version",
                "material.file_version",
                "part.0.material.type",
                "part.0.material.double_sided"
            };
            static const char* malformed_values[] =
            {
                "not_an_integer",
                "999",
                "not_an_integer",
                "not_a_boolean"
            };
            bool* rejected_results[] =
            {
                &malformed_version_rejected,
                &unsupported_version_rejected,
                &malformed_integer_rejected,
                &malformed_boolean_rejected
            };
            size_t malformed_index;

            for (malformed_index = 0U;
                 malformed_index < sizeof(malformed_keys) / sizeof(malformed_keys[0]);
                 ++malformed_index)
            {
                henka_settings* malformed_settings = NULL;
                henka_material_asset* malformed_reload = NULL;
                henka_material before_malformed_reload = asset->material;
                const uint64_t revision_before_malformed_reload = asset->revision;
                uint64_t revision_after_malformed_reload = UINT64_MAX;
                henka_result malformed_result = HENKA_ERROR_UNKNOWN;
                henka_result restore_result = HENKA_ERROR_UNKNOWN;
                bool malformed_file_written = false;

                if (henka_settings_create(&malformed_settings) == HENKA_SUCCESS &&
                    henka_settings_load_file(malformed_settings, material_path) == HENKA_SUCCESS &&
                    henka_settings_set_string(
                        malformed_settings,
                        malformed_keys[malformed_index],
                        malformed_values[malformed_index]) == HENKA_SUCCESS &&
                    henka_settings_save_file(malformed_settings, material_path) == HENKA_SUCCESS)
                {
                    malformed_file_written = true;
                    malformed_result = henka_assets_reload_native_material_asset(
                        manager, material_path, &malformed_reload);
                }
                henka_settings_destroy(malformed_settings);
                *rejected_results[malformed_index] = malformed_file_written &&
                    malformed_result == HENKA_ERROR_ASSET_SOURCE && malformed_reload == NULL &&
                    asset->revision == revision_before_malformed_reload &&
                    henka_assets_get_material_asset_revision(
                        asset, &revision_after_malformed_reload) == HENKA_SUCCESS &&
                    revision_after_malformed_reload == revision_before_malformed_reload &&
                    asset->material.type == before_malformed_reload.type &&
                    asset->material.double_sided == before_malformed_reload.double_sided;
                restore_result = henka_assets_save_native_material_file(
                    manager, ".", material_path, &authored);
                if (restore_result == HENKA_SUCCESS)
                {
                    henka_material_asset* restored_asset = NULL;
                    restore_result = henka_assets_reload_native_material_asset(
                        manager, material_path, &restored_asset);
                    if (restored_asset != asset) restore_result = HENKA_ERROR_UNKNOWN;
                }
                if (restore_result != HENKA_SUCCESS)
                {
                    *rejected_results[malformed_index] = false;
                }
            }
        }
        if (henka_test_write_file(
                material_path, malformed_text, strlen(malformed_text)))
        {
            const uint64_t old_revision = asset->revision;
            const float old_base_color_y = asset->material.base_color.y;
            const henka_result malformed_result = henka_assets_reload_native_material_asset(
                manager, material_path, &reloaded);
            malformed_reload_transactional = malformed_result != HENKA_SUCCESS &&
                reloaded == NULL && asset->revision == old_revision &&
                asset->material.base_color.y == old_base_color_y;
        }
        if (henka_assets_save_native_material_file(
                manager, ".", material_path, &authored) == HENKA_SUCCESS)
        {
            henka_material_asset* direct_reload_output = (henka_material_asset*)1;
            henka_material_asset* generic_reload_output = (henka_material_asset*)1;
            henka_material before_limit = asset->material;
            henka_asset_metadata metadata_before;
            henka_asset_metadata metadata_after;
            const uint64_t revision_before_limit = asset->revision;
            uint64_t observed_revision = 0U;
            henka_result direct_result = HENKA_ERROR_UNKNOWN;
            henka_result generic_result = HENKA_ERROR_UNKNOWN;
            bool metadata_before_valid;
            bool metadata_after_valid;

            memset(&metadata_before, 0, sizeof(metadata_before));
            memset(&metadata_after, 0, sizeof(metadata_after));
            metadata_before_valid = henka_assets_get_material_metadata(
                manager, asset, &metadata_before) == HENKA_SUCCESS;
            asset->revision = UINT64_MAX;
            direct_result = henka_assets_reload_native_material_asset(
                manager, material_path, &direct_reload_output);
            generic_result = henka_assets_reload_material_asset(
                manager, asset, &generic_reload_output);
            metadata_after_valid = henka_assets_get_material_metadata(
                manager, asset, &metadata_after) == HENKA_SUCCESS;
            revision_exhaustion_rejected = metadata_before_valid && metadata_after_valid &&
                direct_result == HENKA_ERROR_LIMIT && generic_result == HENKA_ERROR_LIMIT &&
                direct_reload_output == NULL && generic_reload_output == NULL &&
                asset->revision == UINT64_MAX &&
                henka_assets_get_material_asset_revision(
                    asset, &observed_revision) == HENKA_SUCCESS &&
                observed_revision == UINT64_MAX &&
                asset->material.shader == before_limit.shader &&
                asset->material.base_color_texture == before_limit.base_color_texture &&
                asset->material.base_color.x == before_limit.base_color.x &&
                asset->material.base_color.y == before_limit.base_color.y &&
                asset->material.base_color.z == before_limit.base_color.z &&
                asset->material.base_color.w == before_limit.base_color.w &&
                asset->material.roughness == before_limit.roughness &&
                metadata_after.type == metadata_before.type &&
                metadata_after.loaded == metadata_before.loaded &&
                metadata_after.fallback == metadata_before.fallback &&
                metadata_after.reload_supported == metadata_before.reload_supported &&
                strcmp(metadata_after.source_path, metadata_before.source_path) == 0 &&
                strcmp(metadata_after.display_name, metadata_before.display_name) == 0;
            asset->revision = revision_before_limit;
        }
        oversized = henka_malloc(HENKA_MATERIAL_MAX_FILE_BYTES + 1U);
        if (oversized != NULL)
        {
            memset(oversized, 'x', HENKA_MATERIAL_MAX_FILE_BYTES + 1U);
            if (henka_test_write_file(
                    oversized_path, oversized, HENKA_MATERIAL_MAX_FILE_BYTES + 1U))
            {
                henka_material_asset* oversized_asset = NULL;
                const size_t old_count = manager->material_count;
                oversized_rejected = henka_assets_load_native_material_asset(
                    manager, ".", oversized_path, &authored, &oversized_asset) == HENKA_ERROR_LIMIT &&
                    oversized_asset == NULL && manager->material_count == old_count;
            }
        }
        {
            henka_material_asset* traversal_asset = NULL;
            traversal_rejected = henka_assets_save_native_material_file(
                    manager, ".", "../outside.material", &authored) == HENKA_ERROR_INVALID_ARGUMENT &&
                henka_assets_load_native_material_asset(
                    manager, ".", "../outside.material", &authored,
                    &traversal_asset) == HENKA_ERROR_INVALID_ARGUMENT &&
                traversal_asset == NULL;
        }
    }

    henka_free(oversized);
    henka_asset_manager_destroy(manager);
    (void)remove(material_path);
    (void)remove(tiny_float_path);
    (void)remove(oversized_path);
    (void)remove(embedded_nul_path);
    (void)remove(legacy_path);
    HENKA_TEST_ASSERT(saved && loaded_ok);
    HENKA_TEST_ASSERT(tiny_float_round_trip);
    HENKA_TEST_ASSERT(values_round_trip && metadata_ok && canonical_identity &&
        output_slot_preserved && reload_stable && instance_override_preserved);
    HENKA_TEST_ASSERT(legacy_version_accepted);
    HENKA_TEST_ASSERT(malformed_version_rejected);
    HENKA_TEST_ASSERT(unsupported_version_rejected);
    HENKA_TEST_ASSERT(malformed_integer_rejected);
    HENKA_TEST_ASSERT(malformed_boolean_rejected);
    HENKA_TEST_ASSERT(embedded_nul_load_rejected);
    HENKA_TEST_ASSERT(embedded_nul_reload_transactional);
    HENKA_TEST_ASSERT(malformed_reload_transactional && oversized_rejected &&
        traversal_rejected && revision_exhaustion_rejected);
}

static void henka_test_native_material_missing_dependency_is_not_published(void)
{
    static const char* source_path = "build/test_tmp/native-material-transaction.material";
    static const char* invalid_path = "build/test_tmp/native-material-invalid-transaction.material";
    static const char* missing_texture_path = "build/test_tmp/native-material-real-missing-texture.png";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager = NULL;
    henka_asset_manager* load_manager = NULL;
    henka_asset_manager* reload_manager = NULL;
    henka_shader* shader = NULL;
    henka_material material = henka_material_default();
    henka_settings* settings = NULL;
    henka_material_asset* invalid_asset = NULL;
    henka_material_asset* reload_asset = NULL;
    henka_material_asset* reloaded_asset = NULL;
    henka_texture* initial_texture = NULL;
    henka_texture* changed_texture = NULL;
    henka_material prior_reload_material = henka_material_default();
    henka_asset_metadata prior_reload_metadata = {0};
    henka_result load_result = HENKA_ERROR_UNKNOWN;
    henka_result reload_result = HENKA_ERROR_UNKNOWN;
    size_t load_texture_count_before = 0U;
    uint64_t load_resident_bytes_before = 0U;
    uint64_t load_uploaded_bytes_before = 0U;
    size_t reload_texture_count_before = 0U;
    uint64_t reload_resident_bytes_before = 0U;
    uint64_t reload_uploaded_bytes_before = 0U;
    bool engine_created = false;
    bool source_saved = false;
    bool dependency_fixtures_written = false;
    bool load_attempted = false;
    bool load_transactional = false;
    bool reload_attempted = false;
    bool reload_transactional = false;

    config.application_name = "Henka Native Material Dependency Failure Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) == HENKA_SUCCESS)
    {
        engine_created = true;
        manager = henka_engine_get_asset_manager(engine);
        if (manager != NULL &&
            henka_assets_load_shader(
                manager,
                "assets/shaders/basic_lit.vert",
                "assets/shaders/basic_lit.frag", &shader) == HENKA_SUCCESS &&
            henka_assets_load_texture(
                manager, "assets/textures/cube_albedo.png", &initial_texture) == HENKA_SUCCESS &&
            henka_assets_load_texture(
                manager, "assets/textures/ground_checker.png", &changed_texture) == HENKA_SUCCESS)
        {
            material.shader = shader;
            material.base_color_texture = initial_texture;
            material.use_texture = true;
            source_saved = henka_assets_save_native_material_file(
                manager, ".", source_path, &material) == HENKA_SUCCESS;
            if (source_saved &&
                henka_settings_create(&settings) == HENKA_SUCCESS &&
                henka_settings_load_file(settings, source_path) == HENKA_SUCCESS &&
                henka_settings_set_string(
                    settings,
                    "part.0.material.normal_texture",
                    missing_texture_path) == HENKA_SUCCESS &&
                henka_settings_save_file(settings, invalid_path) == HENKA_SUCCESS &&
                henka_asset_manager_create(engine, &load_manager) == HENKA_SUCCESS)
            {
                dependency_fixtures_written = true;
                load_texture_count_before = load_manager->texture_count;
                load_resident_bytes_before = load_manager->texture_resident_bytes;
                load_uploaded_bytes_before = load_manager->texture_uploaded_bytes;
                load_result = henka_assets_load_native_material_asset(
                    load_manager, ".", invalid_path, &material, &invalid_asset);
                load_attempted = true;
                load_transactional = load_result == HENKA_ERROR_ASSET_SOURCE &&
                    invalid_asset == NULL && load_manager->material_count == 0U &&
                    load_manager->texture_count == load_texture_count_before &&
                    load_manager->texture_resident_bytes == load_resident_bytes_before &&
                    load_manager->texture_uploaded_bytes == load_uploaded_bytes_before;
                if (!load_transactional)
                {
                    fprintf(stderr,
                        "native material load rollback result=%s output=%p materials=%zu textures=%zu/%zu resident=%llu/%llu uploaded=%llu/%llu\n",
                        henka_result_to_string(load_result),
                        (void*)invalid_asset,
                        load_manager->material_count,
                        load_manager->texture_count,
                        load_texture_count_before,
                        (unsigned long long)load_manager->texture_resident_bytes,
                        (unsigned long long)load_resident_bytes_before,
                        (unsigned long long)load_manager->texture_uploaded_bytes,
                        (unsigned long long)load_uploaded_bytes_before);
                }
            }
            henka_settings_destroy(settings);
            settings = NULL;

            if (dependency_fixtures_written &&
                henka_asset_manager_create(engine, &reload_manager) == HENKA_SUCCESS &&
                henka_assets_load_native_material_asset(
                    reload_manager, ".", source_path, &material, &reload_asset) == HENKA_SUCCESS &&
                reload_asset != NULL &&
                henka_assets_get_material_metadata(
                    reload_manager, reload_asset, &prior_reload_metadata) == HENKA_SUCCESS)
            {
                prior_reload_material = reload_asset->material;
                material.base_color_texture = changed_texture;
                material.roughness = 0.42f;
                if (henka_assets_save_native_material_file(
                        manager, ".", source_path, &material) == HENKA_SUCCESS &&
                    henka_settings_create(&settings) == HENKA_SUCCESS &&
                    henka_settings_load_file(settings, source_path) == HENKA_SUCCESS &&
                    henka_settings_set_string(
                        settings,
                        "part.0.material.normal_texture",
                        missing_texture_path) == HENKA_SUCCESS &&
                    henka_settings_save_file(settings, source_path) == HENKA_SUCCESS)
                {
                    reload_texture_count_before = reload_manager->texture_count;
                    reload_resident_bytes_before = reload_manager->texture_resident_bytes;
                    reload_uploaded_bytes_before = reload_manager->texture_uploaded_bytes;
                    reload_result = henka_assets_reload_native_material_asset(
                        reload_manager, source_path, &reloaded_asset);
                    reload_attempted = true;
                    reload_transactional = reload_result == HENKA_ERROR_ASSET_SOURCE &&
                        reloaded_asset == NULL && reload_asset->revision == 1U &&
                        reload_asset->material.base_color_texture == prior_reload_material.base_color_texture &&
                        reload_asset->material.roughness == prior_reload_material.roughness &&
                        reload_manager->texture_count == reload_texture_count_before &&
                        reload_manager->texture_resident_bytes == reload_resident_bytes_before &&
                        reload_manager->texture_uploaded_bytes == reload_uploaded_bytes_before &&
                        reload_asset->metadata.loaded == prior_reload_metadata.loaded &&
                        reload_asset->metadata.fallback == prior_reload_metadata.fallback &&
                        reload_asset->metadata.reload_supported == prior_reload_metadata.reload_supported &&
                        strcmp(reload_asset->metadata.source_path, prior_reload_metadata.source_path) == 0;
                    if (!reload_transactional)
                    {
                        fprintf(stderr,
                            "native material reload rollback result=%s output=%p revision=%llu textures=%zu/%zu resident=%llu/%llu uploaded=%llu/%llu\n",
                            henka_result_to_string(reload_result),
                            (void*)reloaded_asset,
                            (unsigned long long)reload_asset->revision,
                            reload_manager->texture_count,
                            reload_texture_count_before,
                            (unsigned long long)reload_manager->texture_resident_bytes,
                            (unsigned long long)reload_resident_bytes_before,
                            (unsigned long long)reload_manager->texture_uploaded_bytes,
                            (unsigned long long)reload_uploaded_bytes_before);
                    }
                }
            }
        }
    }

    henka_settings_destroy(settings);
    henka_asset_manager_destroy(reload_manager);
    henka_asset_manager_destroy(load_manager);
    henka_engine_destroy(engine);
    (void)remove(source_path);
    (void)remove(invalid_path);
    HENKA_TEST_ASSERT(engine_created);
    HENKA_TEST_ASSERT(source_saved);
    HENKA_TEST_ASSERT(dependency_fixtures_written);
    HENKA_TEST_ASSERT(load_attempted);
    HENKA_TEST_ASSERT(load_transactional);
    HENKA_TEST_ASSERT(reload_attempted);
    HENKA_TEST_ASSERT(reload_transactional);
}

static void henka_test_material_dependency_failure_is_transactional(void)
{
    static const char* material_only_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* failed_material_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"data:application/octet-stream;base64,AQID\"},"
        "{\"uri\":\"../outside.png\"}],"
        "\"textures\":[{\"source\":0},{\"source\":1}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}},"
        "\"normalTexture\":{\"index\":1}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    const char* path = "build/test_tmp/transactional-material.gltf";
    henka_asset_manager load_manager;
    henka_asset_manager reload_manager;
    henka_asset_texture_entry load_texture_entries[2];
    henka_asset_texture_entry reload_texture_entries[2];
    henka_engine load_engine;
    henka_engine reload_engine;
    henka_renderer load_renderer;
    henka_renderer reload_renderer;
    henka_texture load_fallback;
    henka_texture reload_fallback;
    henka_shader load_shader;
    henka_shader reload_shader;
    henka_material_asset* loaded_asset = NULL;
    henka_material_asset* reloaded_asset = NULL;
    henka_material_asset* reload_target = NULL;
    henka_result result;
    bool load_transactional;
    bool reload_transactional;
    size_t index;

    memset(&load_manager, 0, sizeof(load_manager));
    memset(&reload_manager, 0, sizeof(reload_manager));
    memset(load_texture_entries, 0, sizeof(load_texture_entries));
    memset(reload_texture_entries, 0, sizeof(reload_texture_entries));
    memset(&load_engine, 0, sizeof(load_engine));
    memset(&reload_engine, 0, sizeof(reload_engine));
    memset(&load_renderer, 0, sizeof(load_renderer));
    memset(&reload_renderer, 0, sizeof(reload_renderer));
    memset(&load_fallback, 0, sizeof(load_fallback));
    memset(&reload_fallback, 0, sizeof(reload_fallback));
    memset(&load_shader, 0, sizeof(load_shader));
    memset(&reload_shader, 0, sizeof(reload_shader));
    load_engine.asset_base_path = "";
    reload_engine.asset_base_path = "";
    load_manager.engine = &load_engine;
    reload_manager.engine = &reload_engine;
    load_manager.error_texture = &load_fallback;
    reload_manager.error_texture = &reload_fallback;
    load_manager.texture_entries = load_texture_entries;
    reload_manager.texture_entries = reload_texture_entries;
    load_manager.texture_capacity = sizeof(load_texture_entries) / sizeof(load_texture_entries[0]);
    reload_manager.texture_capacity = sizeof(reload_texture_entries) / sizeof(reload_texture_entries[0]);
    load_fallback.renderer = &load_renderer;
    load_fallback.backend_data = (void*)1;
    load_fallback.width = 2;
    load_fallback.height = 2;
    reload_fallback.renderer = &reload_renderer;
    reload_fallback.backend_data = (void*)1;
    reload_fallback.width = 2;
    reload_fallback.height = 2;

    HENKA_TEST_ASSERT(henka_test_write_file(
        path,
        failed_material_gltf,
        strlen(failed_material_gltf)));
    result = henka_assets_load_gltf_material_asset(
        &load_manager,
        path,
        &load_shader,
        &loaded_asset);
    load_transactional = result != HENKA_SUCCESS && loaded_asset == NULL &&
        load_manager.texture_count == 0U && load_manager.texture_resident_bytes == 0U &&
        load_manager.texture_uploaded_bytes == 0U;
    for (index = 0U; index < load_manager.texture_count; ++index)
    {
        load_manager.texture_entries[index].texture->backend_data = NULL;
        load_manager.texture_entries[index].texture->owns_backend = false;
        henka_texture_destroy_owned(load_manager.texture_entries[index].texture);
        henka_free(load_manager.texture_entries[index].key);
        henka_free(load_manager.texture_entries[index].source_path);
        henka_free(load_manager.texture_entries[index].display_name);
    }
    load_manager.texture_count = 0U;

    HENKA_TEST_ASSERT(henka_test_write_file(
        path,
        material_only_gltf,
        strlen(material_only_gltf)));
    result = henka_assets_load_gltf_material_asset(
        &reload_manager,
        path,
        &reload_shader,
        &reload_target);
    if (result == HENKA_SUCCESS && reload_target != NULL)
    {
        HENKA_TEST_ASSERT(henka_test_write_file(
            path,
            failed_material_gltf,
            strlen(failed_material_gltf)));
        result = henka_assets_reload_gltf_material_asset(
            &reload_manager,
            path,
            &reloaded_asset);
        reload_transactional = result != HENKA_SUCCESS && reloaded_asset == NULL &&
            reload_target->revision == 1U && reload_target->material.shader == &reload_shader &&
            reload_target->material.base_color_texture == NULL && reload_manager.texture_count == 0U &&
            reload_manager.texture_resident_bytes == 0U && reload_manager.texture_uploaded_bytes == 0U;
    }
    else
    {
        reload_transactional = false;
    }

    for (index = 0U; index < reload_manager.texture_count; ++index)
    {
        reload_manager.texture_entries[index].texture->backend_data = NULL;
        reload_manager.texture_entries[index].texture->owns_backend = false;
        henka_texture_destroy_owned(reload_manager.texture_entries[index].texture);
        henka_free(reload_manager.texture_entries[index].key);
        henka_free(reload_manager.texture_entries[index].source_path);
        henka_free(reload_manager.texture_entries[index].display_name);
    }
    if (reload_manager.material_count > 0U && reload_manager.material_entries[0] != NULL)
    {
        henka_free(reload_manager.material_entries[0]->key);
        henka_free(reload_manager.material_entries[0]->source_path);
        henka_free(reload_manager.material_entries[0]->display_name);
        henka_free(reload_manager.material_entries[0]);
    }
    henka_free(reload_manager.material_entries);
    (void)remove(path);
    HENKA_TEST_ASSERT(load_transactional);
    HENKA_TEST_ASSERT(reload_transactional);
}

static void henka_test_gltf_scene_dependency_failure_is_transactional(void)
{
    static const char* empty_scene_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"metallicFactor\":0.7}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}],"
        "\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
    static const char* failed_scene_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"data:application/octet-stream;base64,AQID\"},"
        "{\"uri\":\"../outside.png\"}],"
        "\"textures\":[{\"source\":0},{\"source\":1}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}},"
        "{\"normalTexture\":{\"index\":1}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0},"
        "{\"attributes\":{\"POSITION\":0},\"material\":1}]}],"
        "\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
    const char* path = "build/test_tmp/transactional-scene.gltf";
    henka_asset_manager load_manager;
    henka_asset_manager reload_manager;
    henka_asset_texture_entry load_texture_entries[2];
    henka_asset_texture_entry reload_texture_entries[2];
    henka_gltf_scene_asset* load_asset = NULL;
    henka_gltf_scene_asset* reload_asset = NULL;
    henka_gltf_scene_asset* reload_target = NULL;
    henka_gltf_scene_asset* reload_scene_entries[1];
    henka_gltf_scene_asset* load_scene_entries[1];
    henka_engine* engine = NULL;
    henka_texture load_fallback;
    henka_texture reload_fallback;
    henka_shader load_shader;
    henka_shader reload_shader;
    bool load_transactional;
    bool reload_transactional;
    henka_result result;
    size_t index;
    henka_engine_config config;

    memset(&load_manager, 0, sizeof(load_manager));
    memset(&reload_manager, 0, sizeof(reload_manager));
    memset(load_texture_entries, 0, sizeof(load_texture_entries));
    memset(reload_texture_entries, 0, sizeof(reload_texture_entries));
    memset(load_scene_entries, 0, sizeof(load_scene_entries));
    memset(reload_scene_entries, 0, sizeof(reload_scene_entries));
    memset(&load_fallback, 0, sizeof(load_fallback));
    memset(&reload_fallback, 0, sizeof(reload_fallback));
    memset(&load_shader, 0, sizeof(load_shader));
    memset(&reload_shader, 0, sizeof(reload_shader));
    memset(&config, 0, sizeof(config));
    config.application_name = "Henka Scene Transaction Test";
    config.window_width = 320;
    config.window_height = 240;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    load_manager.engine = engine;
    reload_manager.engine = engine;
    load_manager.error_texture = &load_fallback;
    reload_manager.error_texture = &reload_fallback;
    load_manager.texture_entries = load_texture_entries;
    reload_manager.texture_entries = reload_texture_entries;
    load_manager.texture_capacity = sizeof(load_texture_entries) / sizeof(load_texture_entries[0]);
    reload_manager.texture_capacity = sizeof(reload_texture_entries) / sizeof(reload_texture_entries[0]);
    load_manager.gltf_scene_entries = load_scene_entries;
    reload_manager.gltf_scene_entries = reload_scene_entries;
    load_manager.gltf_scene_capacity = sizeof(load_scene_entries) / sizeof(load_scene_entries[0]);
    reload_manager.gltf_scene_capacity = sizeof(reload_scene_entries) / sizeof(reload_scene_entries[0]);
    load_fallback.renderer = engine->renderer;
    load_fallback.backend_data = (void*)1;
    load_fallback.width = 2;
    load_fallback.height = 2;
    reload_fallback.renderer = engine->renderer;
    reload_fallback.backend_data = (void*)1;
    reload_fallback.width = 2;
    reload_fallback.height = 2;

    HENKA_TEST_ASSERT(henka_test_write_file(
        path,
        failed_scene_gltf,
        strlen(failed_scene_gltf)));
    result = henka_assets_load_gltf_scene_asset(
        &load_manager,
        path,
        &load_shader,
        &load_asset);
    load_transactional = result != HENKA_SUCCESS && load_asset == NULL &&
        load_manager.gltf_scene_count == 0U && load_manager.texture_count == 0U &&
        load_manager.texture_resident_bytes == 0U && load_manager.texture_uploaded_bytes == 0U;
    for (index = 0U; index < load_manager.texture_count; ++index)
    {
        load_manager.texture_entries[index].texture->backend_data = NULL;
        load_manager.texture_entries[index].texture->owns_backend = false;
        henka_texture_destroy_owned(load_manager.texture_entries[index].texture);
        henka_free(load_manager.texture_entries[index].key);
        henka_free(load_manager.texture_entries[index].source_path);
        henka_free(load_manager.texture_entries[index].display_name);
    }
    load_manager.texture_count = 0U;

    HENKA_TEST_ASSERT(henka_test_write_file(
        path,
        empty_scene_gltf,
        strlen(empty_scene_gltf)));
    result = henka_assets_load_gltf_scene_asset(
        &reload_manager,
        path,
        &reload_shader,
        &reload_target);
    if (result == HENKA_SUCCESS && reload_target != NULL)
    {
        HENKA_TEST_ASSERT(henka_test_write_file(
            path,
            failed_scene_gltf,
            strlen(failed_scene_gltf)));
        result = henka_assets_reload_gltf_scene_asset(
            &reload_manager,
            path,
            &reload_asset);
        reload_transactional = result != HENKA_SUCCESS && reload_asset == NULL &&
            reload_manager.gltf_scene_count == 1U && reload_scene_entries[0] == reload_target &&
            reload_target->revision == 1U && reload_target->data.primitive_count == 1U &&
            reload_manager.texture_count == 0U && reload_manager.texture_resident_bytes == 0U &&
            reload_manager.texture_uploaded_bytes == 0U;
    }
    else
    {
        reload_transactional = false;
    }

    for (index = 0U; index < reload_manager.texture_count; ++index)
    {
        reload_manager.texture_entries[index].texture->backend_data = NULL;
        reload_manager.texture_entries[index].texture->owns_backend = false;
        henka_texture_destroy_owned(reload_manager.texture_entries[index].texture);
        henka_free(reload_manager.texture_entries[index].key);
        henka_free(reload_manager.texture_entries[index].source_path);
        henka_free(reload_manager.texture_entries[index].display_name);
    }
    if (reload_scene_entries[0] != NULL)
    {
        for (index = 0U; index < reload_scene_entries[0]->data.primitive_count; ++index)
        {
            henka_mesh_destroy_owned(reload_scene_entries[0]->primitive_meshes[index]);
        }
        henka_free(reload_scene_entries[0]->primitive_meshes);
        for (index = 0U; index < reload_scene_entries[0]->material_slot_count; ++index)
            henka_free(reload_scene_entries[0]->material_assets[index]);
        henka_free(reload_scene_entries[0]->material_assets);
        henka_free(reload_scene_entries[0]->materials);
        henka_free(reload_scene_entries[0]->material_ready);
        henka_model_scene_data_destroy(&reload_scene_entries[0]->data);
        henka_free(reload_scene_entries[0]->key);
        henka_free(reload_scene_entries[0]->source_path);
        henka_free(reload_scene_entries[0]->display_name);
        henka_free(reload_scene_entries[0]);
    }
    reload_manager.texture_count = 0U;
    reload_manager.gltf_scene_count = 0U;
    (void)remove(path);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(load_transactional);
    HENKA_TEST_ASSERT(reload_transactional);
}

static void henka_test_gltf_scene_extended_lights_are_transactional(void)
{
    henka_asset_manager manager={0};
    static henka_gltf_scene_asset asset;
    henka_model_scene_node nodes[6]={0};
    size_t root_offsets[1]={0},root_counts[1]={5};
    int roots[6]={0,1,2,3,4,5};
    henka_model_scene_light lights[5]={0};
    henka_mesh mesh={0};henka_shader shader={0};
    henka_model_scene_primitive primitive={0};henka_mesh* meshes[]={&mesh};
    henka_scene* target=NULL;
    henka_entity existing;
    size_t entity_count=SIZE_MAX;
    uint64_t revision;
    memset(&asset,0,sizeof(asset));
    asset.data.nodes=nodes;asset.data.scene_root_offsets=root_offsets;asset.data.scene_root_counts=root_counts;
    asset.data.scene_root_nodes=roots;asset.data.lights=lights;asset.data.scene_count=1;
    asset.data.scene_root_node_count=5;asset.data.node_count=5;asset.data.light_count=5;
    for(size_t i=0;i<5;++i){
        nodes[i].parent_index=-1;nodes[i].mesh_index=-1;nodes[i].camera_index=-1;nodes[i].light_index=(int)i;
        nodes[i].world_matrix=henka_mat4_identity();nodes[i].world_matrix.m[12]=(float)i;
        nodes[i].world_transform=henka_transform_identity();
        lights[i].type=HENKA_MODEL_SCENE_LIGHT_POINT;lights[i].color=(henka_vec3){1,.8f,.6f};
        lights[i].intensity=(float)(i+1);lights[i].range=12.0f;
    }
    HENKA_TEST_ASSERT(henka_scene_create(&target)==HENKA_SUCCESS);
    existing=henka_scene_create_entity_named(target,"Existing");
    HENKA_TEST_ASSERT(existing!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(&manager,&asset,target,"Imported ",&entity_count)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(entity_count==0U&&henka_scene_get_entity_count(target)==1U);
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(target,existing)&&henka_scene_get_light_count(target)==5U);
    for(uint32_t i=0;i<5;++i){
        henka_scene_light_desc light;
        HENKA_TEST_ASSERT(henka_scene_get_light(target,i,&light)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(light.position.x,(float)i,.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(light.intensity,(float)(i+1),.0001f);
    }
    revision=henka_scene_get_render_revision(target);
    lights[4].intensity=-1.0f; /* failure after four further candidate additions */
    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(&manager,&asset,target,"Invalid ",&entity_count)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(entity_count==0&&henka_scene_get_light_count(target)==5U&&henka_scene_get_render_revision(target)==revision);
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(target,existing));
    /* Combined actual mesh-bearing candidate: first construct the mesh
       entity and four valid additional lights, then fail the fifth. */
    asset.data.node_count=6;asset.data.scene_root_node_count=6;root_counts[0]=6;
    nodes[5].parent_index=-1;nodes[5].mesh_index=0;nodes[5].camera_index=-1;
    nodes[5].light_index=-1;nodes[5].world_transform=henka_transform_identity();
    nodes[5].world_matrix=henka_mat4_identity();
    asset.shader=&shader;asset.data.primitives=&primitive;asset.primitive_meshes=meshes;
    asset.data.primitive_count=1;primitive.mesh_index=0;primitive.material_index=-1;
    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(&manager,&asset,target,"Invalid mesh + lights ",&entity_count)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(entity_count==0&&henka_scene_get_entity_count(target)==1U);
    HENKA_TEST_ASSERT(henka_scene_get_light_count(target)==5U&&henka_scene_get_render_revision(target)==revision);
    lights[4].intensity=5.0f;
    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(&manager,&asset,target,"Valid mesh + lights ",&entity_count)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(entity_count==1U&&henka_scene_get_entity_count(target)==2U&&henka_scene_get_light_count(target)==10U);
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(target,existing));
    henka_scene_destroy(target);
}

static void henka_test_gltf_scene_instantiation_preserves_mutator_errors(void)
{
    henka_asset_manager manager;
    static henka_gltf_scene_asset asset;
    henka_model_scene_node nodes[1] = {0};
    size_t root_offsets[1] = {0};
    size_t root_counts[1] = {0};
    int roots[1] = {0};
    henka_mesh mesh;
    henka_shader shader;
    henka_material invalid_material;
    henka_scene* target = NULL;
    size_t entity_count = SIZE_MAX;

    memset(&manager, 0, sizeof(manager));
    memset(&asset, 0, sizeof(asset));
    memset(&mesh, 0, sizeof(mesh));
    memset(&shader, 0, sizeof(shader));
    asset.shader = &shader;
    asset.data.nodes = nodes;
    asset.data.scene_root_offsets = root_offsets;
    asset.data.scene_root_counts = root_counts;
    asset.data.scene_root_nodes = roots;
    asset.data.scene_count = 1U;
    asset.data.active_scene_index = 0U;
    asset.data.scene_root_counts[0] = 1U;
    asset.data.scene_root_nodes[0] = 0;
    asset.data.node_count = 1U;
    asset.data.nodes[0].parent_index = -1;
    asset.data.nodes[0].mesh_index = 0;
    asset.data.nodes[0].camera_index = -1;
    asset.data.nodes[0].light_index = -1;
    asset.data.nodes[0].world_transform = henka_transform_identity();
    henka_model_scene_primitive primitive = {0};
    henka_mesh* primitive_meshes[1] = {NULL};
    asset.data.primitives = &primitive;
    asset.primitive_meshes = primitive_meshes;
    asset.data.primitive_count = 1U;
    asset.data.primitives[0].mesh_index = 0U;
    asset.data.primitives[0].material_index = 0;
    asset.primitive_meshes[0] = &mesh;
    henka_material materials[1] = {0};
    henka_material_asset wrapper = {0};
    henka_material_asset* wrappers[1] = {&wrapper};
    bool ready[1] = {true};
    asset.materials = materials;
    asset.material_assets = wrappers;
    asset.material_ready = ready;
    asset.material_slot_count = 1U;
    asset.data.material_count = 1U;
    invalid_material = henka_material_default();
    invalid_material.shader = &shader;
    invalid_material.roughness = 0.0f;
    asset.materials[0] = invalid_material;
    asset.material_assets[0]->material = invalid_material;
    asset.material_assets[0]->revision = 1U;

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(
        &manager, &asset, target, "Invalid Material ", &entity_count) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(entity_count == 0U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == 0U);
    henka_scene_destroy(target);
}

static void henka_test_gltf_scene_instantiation_preserves_global_bindings(void)
{
    henka_asset_manager manager;
    static henka_gltf_scene_asset asset;
    henka_model_scene_node nodes[2] = {0};
    size_t root_offsets[1] = {0};
    size_t root_counts[1] = {0};
    int roots[2] = {0};
    henka_model_scene_light lights[2] = {0};
    henka_model_scene_camera cameras[1] = {0};
    henka_mesh mesh;
    henka_shader shader;
    henka_scene* target = NULL;
    henka_camera initial_camera;
    henka_camera after_camera;
    henka_scene_light_desc initial_light;
    henka_scene_light_desc after_light;
    henka_entity existing;
    size_t entity_count = SIZE_MAX;
    uint64_t render_revision_before;
    uint64_t content_revision_before;

    memset(&manager, 0, sizeof(manager));
    memset(&asset, 0, sizeof(asset));
    memset(&mesh, 0, sizeof(mesh));
    memset(&shader, 0, sizeof(shader));
    asset.shader = &shader;
    asset.data.nodes = nodes;
    asset.data.scene_root_offsets = root_offsets;
    asset.data.scene_root_counts = root_counts;
    asset.data.scene_root_nodes = roots;
    asset.data.lights = lights;
    asset.data.cameras = cameras;
    asset.data.scene_count = 1U;
    asset.data.active_scene_index = 0U;
    asset.data.scene_root_counts[0] = 2U;
    asset.data.scene_root_nodes[0] = 0;
    asset.data.scene_root_nodes[1] = 1;
    asset.data.node_count = 2U;
    asset.data.nodes[0].parent_index = -1;
    asset.data.nodes[0].mesh_index = 0;
    asset.data.nodes[0].camera_index = 0;
    asset.data.nodes[0].light_index = 0;
    asset.data.nodes[0].world_matrix = henka_mat4_identity();
    asset.data.nodes[0].world_transform = henka_transform_identity();
    asset.data.nodes[1].parent_index = -1;
    asset.data.nodes[1].mesh_index = -1;
    asset.data.nodes[1].camera_index = -1;
    asset.data.nodes[1].light_index = 1;
    asset.data.nodes[1].world_matrix = henka_mat4_identity();
    asset.data.nodes[1].world_transform = henka_transform_identity();
    henka_model_scene_primitive primitive = {0};
    henka_mesh* primitive_meshes[1] = {NULL};
    asset.data.primitives = &primitive;
    asset.primitive_meshes = primitive_meshes;
    asset.data.primitive_count = 1U;
    asset.data.primitives[0].mesh_index = 0U;
    asset.data.primitives[0].material_index = -1;
    asset.primitive_meshes[0] = &mesh;
    asset.data.camera_count = 1U;
    asset.data.cameras[0].camera = henka_camera_create_perspective(
        1.0f,
        1.0f,
        0.1f,
        100.0f);
    asset.data.light_count = 2U;
    asset.data.lights[0].type = HENKA_MODEL_SCENE_LIGHT_POINT;
    asset.data.lights[0].color = (henka_vec3){0.4f, 0.5f, 0.6f};
    asset.data.lights[0].intensity = 3.0f;
    asset.data.lights[0].range = 12.0f;
    asset.data.lights[1] = asset.data.lights[0];
    asset.data.lights[1].intensity = -1.0f;

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    existing = henka_scene_create_entity_named(target, "Existing");
    HENKA_TEST_ASSERT(existing != HENKA_INVALID_ENTITY);
    initial_camera = henka_camera_create_perspective(0.8f, 1.5f, 0.2f, 250.0f);
    initial_camera.position = (henka_vec3){10.0f, 2.0f, 4.0f};
    initial_camera.yaw_radians = 0.4f;
    initial_camera.pitch_radians = -0.2f;
    HENKA_TEST_ASSERT(henka_scene_set_camera(target, &initial_camera) == HENKA_SUCCESS);
    initial_light = (henka_scene_light_desc){
        HENKA_SCENE_LIGHT_SPOT,
        (henka_vec3){4.0f, 5.0f, 6.0f},
        (henka_vec3){0.0f, -1.0f, 0.0f},
        (henka_vec3){0.7f, 0.6f, 0.5f},
        2.0f,
        20.0f,
        0.9f,
        0.7f,
        true, {true,{0,0,1},-.03f,.01f}};
    HENKA_TEST_ASSERT(henka_scene_add_light(target, initial_light, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    {
        uint32_t light_index = UINT32_MAX;
        HENKA_TEST_ASSERT(henka_scene_add_light(target, initial_light, &light_index) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(light_index == 0U);
    }
    render_revision_before = henka_scene_get_render_revision(target);
    content_revision_before = target->content_revision;

    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(
        &manager,
        &asset,
        target,
        "Imported ",
        &entity_count) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(entity_count == 0U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == 1U);
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(target, existing));
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) == render_revision_before);
    HENKA_TEST_ASSERT(target->content_revision == content_revision_before);
    HENKA_TEST_ASSERT(henka_scene_get_camera(target, &after_camera) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&after_camera, &initial_camera, sizeof(after_camera)) == 0);
    HENKA_TEST_ASSERT(henka_scene_get_light(target, 0U, &after_light) == HENKA_SUCCESS);
    /* Compare every canonical light value, not representation padding. */
    HENKA_TEST_ASSERT(henka_local_light_desc_equal(&after_light, &initial_light));
    HENKA_TEST_ASSERT(henka_scene_get_light(target, 1U, &after_light) != HENKA_SUCCESS);
    henka_scene_destroy(target);
}

static void henka_test_gltf_scene_instantiation_revision_limit_is_transactional(void)
{
    henka_asset_manager manager;
    static henka_gltf_scene_asset asset;
    henka_model_scene_node nodes[1] = {0};
    size_t root_offsets[1] = {0};
    size_t root_counts[1] = {0};
    int roots[1] = {0};
    henka_mesh mesh;
    henka_shader shader;
    henka_scene* target = NULL;
    henka_entity existing;
    size_t entity_count = SIZE_MAX;
    uint64_t render_revision_before;
    uint64_t content_revision_before;

    memset(&manager, 0, sizeof(manager));
    memset(&asset, 0, sizeof(asset));
    memset(&mesh, 0, sizeof(mesh));
    memset(&shader, 0, sizeof(shader));
    asset.shader = &shader;
    asset.data.nodes = nodes;
    asset.data.scene_root_offsets = root_offsets;
    asset.data.scene_root_counts = root_counts;
    asset.data.scene_root_nodes = roots;
    asset.data.scene_count = 1U;
    asset.data.active_scene_index = 0U;
    asset.data.scene_root_counts[0] = 1U;
    asset.data.scene_root_nodes[0] = 0;
    asset.data.node_count = 1U;
    asset.data.nodes[0].parent_index = -1;
    asset.data.nodes[0].mesh_index = 0;
    asset.data.nodes[0].camera_index = -1;
    asset.data.nodes[0].light_index = -1;
    asset.data.nodes[0].world_matrix = henka_mat4_identity();
    asset.data.nodes[0].world_transform = henka_transform_identity();
    henka_model_scene_primitive primitive = {0};
    henka_mesh* primitive_meshes[1] = {NULL};
    asset.data.primitives = &primitive;
    asset.primitive_meshes = primitive_meshes;
    asset.data.primitive_count = 1U;
    asset.data.primitives[0].mesh_index = 0U;
    asset.data.primitives[0].material_index = -1;
    asset.primitive_meshes[0] = &mesh;

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    existing = henka_scene_create_entity_named(target, "Existing");
    HENKA_TEST_ASSERT(existing != HENKA_INVALID_ENTITY);
    target->render_revision = UINT64_MAX - UINT64_C(1);
    target->content_revision = UINT64_MAX - UINT64_C(1);
    render_revision_before = henka_scene_get_render_revision(target);
    content_revision_before = target->content_revision;
    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(
        &manager,
        &asset,
        target,
        "Imported ",
        &entity_count) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(entity_count == 0U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == 1U);
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(target, existing));
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) == render_revision_before);
    HENKA_TEST_ASSERT(target->content_revision == content_revision_before);
    henka_scene_destroy(target);
}

static void henka_test_gltf_scene_material_partitions_survive_reimport(void)
{
    static const char* initial_scene =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[{\"name\":\"Import Red\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.9,0.1,0.1,1.0]}},"
        "{\"name\":\"Import Blue\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.1,0.2,0.9,1.0]}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0},"
        "{\"attributes\":{\"POSITION\":0},\"material\":1}]}],"
        "\"nodes\":[{\"name\":\"Partitioned Mesh\",\"mesh\":0}],"
        "\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
    static const char* reimported_scene =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[{\"name\":\"Import Red\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.1,0.8,0.2,1.0]}},"
        "{\"name\":\"Import Blue\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.8,0.1,0.7,1.0]}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0},"
        "{\"attributes\":{\"POSITION\":0},\"material\":1}]}],"
        "\"nodes\":[{\"name\":\"Partitioned Mesh\",\"mesh\":0}],"
        "\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
    const char* path = "build/test_tmp/gltf-scene-material-partitions.gltf";
    const char* stage = "create engine";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_shader* shader = NULL;
    henka_gltf_scene_asset* asset = NULL;
    henka_scene* initial_runtime = NULL;
    henka_scene* reimported_runtime = NULL;
    size_t entity_count = 0U;
    bool passed = false;
    bool fixture_owned = false;
    size_t material_index;

    config.application_name = "Henka glTF Material Partition Reimport Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS) goto cleanup;
    manager = henka_engine_get_asset_manager(engine);
    if (manager == NULL) goto cleanup;
    stage = "check temporary fixture ownership";
    if (!henka_test_file_is_absent(path)) goto cleanup;
    fixture_owned = true;
    stage = "write initial two-material scene";
    if (!henka_test_write_file(path, initial_scene, strlen(initial_scene))) goto cleanup;
    stage = "load and preserve separate imported material partitions";
    if (henka_assets_load_shader(manager, "assets/shaders/basic_lit.vert",
            "assets/shaders/basic_lit.frag", &shader) != HENKA_SUCCESS ||
        henka_assets_load_gltf_scene_asset(manager, path, shader, &asset) != HENKA_SUCCESS ||
        asset == NULL || asset->data.primitive_count != 2U || asset->data.material_count != 2U ||
        asset->data.primitives[0].material_index != 0 ||
        asset->data.primitives[1].material_index != 1 ||
        !asset->material_ready[0] || !asset->material_ready[1]) goto cleanup;
    stage = "instantiate distinct source materials through the imported scene path";
    if (henka_scene_create(&initial_runtime) != HENKA_SUCCESS ||
        henka_assets_instantiate_gltf_scene(manager, asset, initial_runtime,
            "Imported ", &entity_count) != HENKA_SUCCESS || entity_count != 2U) goto cleanup;
    for (material_index = 0U; material_index < 2U; ++material_index)
    {
        henka_entity entity = henka_scene_get_entity_at_index(initial_runtime, material_index);
        const henka_material_asset* bound_asset = NULL;
        if (entity == HENKA_INVALID_ENTITY ||
            henka_scene_get_entity_material_asset(initial_runtime, entity, &bound_asset) != HENKA_SUCCESS ||
            bound_asset != asset->material_assets[material_index]) goto cleanup;
    }
    stage = "rewrite source materials before reimport";
    if (!henka_test_write_file(path, reimported_scene, strlen(reimported_scene))) goto cleanup;
    stage = "reimport retains partition identity and updates source materials";
    if (henka_assets_reload_gltf_scene_asset(manager, path, &asset) != HENKA_SUCCESS ||
        asset == NULL || asset->data.primitive_count != 2U || asset->data.material_count != 2U ||
        asset->data.primitives[0].material_index != 0 ||
        asset->data.primitives[1].material_index != 1 ||
        asset->materials[0].base_color.y < 0.79f ||
        asset->materials[1].base_color.z < 0.69f) goto cleanup;
    stage = "instantiate reimported partitions with their updated materials";
    entity_count = 0U;
    if (henka_scene_create(&reimported_runtime) != HENKA_SUCCESS ||
        henka_assets_instantiate_gltf_scene(manager, asset, reimported_runtime,
            "Reimported ", &entity_count) != HENKA_SUCCESS || entity_count != 2U) goto cleanup;
    for (material_index = 0U; material_index < 2U; ++material_index)
    {
        henka_entity entity = henka_scene_get_entity_at_index(reimported_runtime, material_index);
        const henka_material_asset* bound_asset = NULL;
        henka_material material;
        if (entity == HENKA_INVALID_ENTITY ||
            henka_scene_get_entity_material_asset(reimported_runtime, entity, &bound_asset) != HENKA_SUCCESS ||
            bound_asset != asset->material_assets[material_index] ||
            henka_scene_get_entity_material(reimported_runtime, entity, &material) != HENKA_SUCCESS ||
            (material_index == 0U && material.base_color.y < 0.79f) ||
            (material_index == 1U && material.base_color.z < 0.69f)) goto cleanup;
    }
    passed = true;

cleanup:
    if (reimported_runtime != NULL) henka_scene_destroy(reimported_runtime);
    if (initial_runtime != NULL) henka_scene_destroy(initial_runtime);
    if (engine != NULL) henka_engine_destroy(engine);
    if (fixture_owned && remove(path) != 0 && !henka_test_file_is_absent(path))
    {
        passed = false;
        stage = "remove owned temporary fixture";
    }
    if (!passed) fprintf(stderr, "glTF material partition reimport test failed at: %s\n", stage);
    HENKA_TEST_ASSERT(passed);
}
static void henka_test_gltf_many_primitives_reload(void)
{
    enum { count = 300 };
    static const char prefix[] =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[";
    static const char material[] = "{}";
    static const char meshes[] = "],\"meshes\":[{\"primitives\":[";
    static const char suffix[] = "]}],\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}]}";
    const char* path = "build/test_tmp/gltf-many-primitives.gltf";
    char json[32768];
    size_t length = sizeof(prefix) - 1U;
    size_t index;
    size_t entities = 0U;
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_shader* shader = NULL;
    henka_gltf_scene_asset* asset = NULL;
    henka_gltf_scene_asset* original = NULL;
    henka_scene* runtime = NULL;
    henka_mesh* old_mesh = NULL;
    henka_mesh* observed = NULL;
    const henka_material_asset* old_material = NULL;
    const henka_material_asset* observed_material = NULL;
    bool fixture_owned = false;
    bool passed = false;

    memcpy(json, prefix, length);
    for (index = 0U; index < count; ++index)
    {
        if (index != 0U) json[length++] = ',';
        memcpy(json + length, material, sizeof(material) - 1U);
        length += sizeof(material) - 1U;
    }
    memcpy(json + length, meshes, sizeof(meshes) - 1U);
    length += sizeof(meshes) - 1U;
    for (index = 0U; index < count; ++index)
    {
        int written = snprintf(json + length, sizeof(json) - length,
            "%s{\"attributes\":{\"POSITION\":0},\"material\":%zu}",
            index == 0U ? "" : ",", index);
        if (written < 0 || (size_t)written >= sizeof(json) - length) goto cleanup;
        length += (size_t)written;
    }
    memcpy(json + length, suffix, sizeof(suffix));
    length += sizeof(suffix) - 1U;
    config.application_name = "Henka expandable glTF primitives";
    config.window_width = 320;
    config.window_height = 240;
    config.window_start_hidden = true;
    config.asset_base_path = ".";
    if (!henka_test_file_is_absent(path)) goto cleanup;
    fixture_owned = true;
    if (!henka_test_write_file(path, json, length) ||
        henka_engine_create(&config, &engine) != HENKA_SUCCESS) goto cleanup;
    manager = henka_engine_get_asset_manager(engine);
    if (henka_assets_load_shader(manager, "assets/shaders/basic_lit.vert",
            "assets/shaders/basic_lit.frag", &shader) != HENKA_SUCCESS ||
        henka_assets_load_gltf_scene_asset(manager, path, shader, &asset) != HENKA_SUCCESS ||
        asset->data.primitive_count != count || asset->data.material_count != count ||
        henka_scene_create(&runtime) != HENKA_SUCCESS ||
        henka_assets_instantiate_gltf_scene(manager, asset, runtime, "Many ", &entities) != HENKA_SUCCESS ||
        entities != count) goto cleanup;
    original = asset;
    old_mesh = asset->primitive_meshes[count - 1U];
    old_material = asset->material_assets[count - 1U];
    if (henka_assets_reload_gltf_scene_asset(manager, path, &asset) != HENKA_SUCCESS ||
        asset != original || asset->retired_primitive_mesh_count != count ||
        asset->primitive_meshes[count - 1U] == old_mesh ||
        asset->material_assets[count - 1U] != old_material || old_material->revision != 2U ||
        henka_scene_get_entity_material_asset(runtime, henka_scene_get_entity_at_index(runtime, count - 1U),
            &observed_material) != HENKA_SUCCESS || observed_material != old_material ||
        henka_scene_get_entity_mesh(runtime, henka_scene_get_entity_at_index(runtime, count - 1U),
            &observed) != HENKA_SUCCESS || observed != old_mesh) goto cleanup;
    passed = true;
cleanup:
    henka_scene_destroy(runtime);
    henka_engine_destroy(engine);
    if (fixture_owned && remove(path) != 0 && !henka_test_file_is_absent(path))
        passed = false;
    HENKA_TEST_ASSERT(passed);
}

static void henka_test_real_gltf_scene_asset_production_path(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_shader* shader = NULL;
    henka_gltf_scene_asset* asset = NULL;
    henka_scene* scene = NULL;
    henka_entity entity;
    henka_mesh* mesh = NULL;
    const henka_material_asset* material_asset = NULL;
    henka_camera camera;
    henka_scene_light_desc light;
    uint64_t material_revision = 0U;
    bool material_overridden = true;
    size_t entity_count = 0U;

    config.application_name = "Henka Real glTF Scene Production Path Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    manager = henka_engine_get_asset_manager(engine);
    HENKA_TEST_ASSERT(manager != NULL);
    HENKA_TEST_ASSERT(henka_assets_load_shader(
        manager,
        "assets/shaders/basic_lit.vert",
        "assets/shaders/basic_lit.frag",
        &shader) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_load_gltf_scene_asset(
        manager,
        "assets/models/henka_marker.gltf",
        shader,
        &asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(asset != NULL);
    HENKA_TEST_ASSERT(asset->data.primitive_count == 1U);
    HENKA_TEST_ASSERT(asset->primitive_meshes[0] != NULL);
    HENKA_TEST_ASSERT(asset->material_ready[0]);

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(
        manager,
        asset,
        scene,
        "Imported Marker ",
        &entity_count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(entity_count == 1U);
    entity = henka_scene_get_entity_at_index(scene, 0U);
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(strcmp(
        henka_scene_get_entity_name(scene, entity),
        "Imported Marker Marker") == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, entity, &mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(mesh == asset->primitive_meshes[0]);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset(
        scene, entity, &material_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_asset == asset->material_assets[0]);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset_state(
        scene, entity, &material_revision, &material_overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_revision == asset->material_assets[0]->revision);
    HENKA_TEST_ASSERT(!material_overridden);
    HENKA_TEST_ASSERT(henka_scene_get_camera(scene, &camera) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_light(scene, 0U, &light) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(light.type == HENKA_SCENE_LIGHT_POINT);

    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_mesh_loader_preserves_nonempty_output(void)
{
    henka_asset_manager manager;
    henka_asset_mesh_entry entries[1];
    henka_engine engine;
    henka_mesh fallback_mesh;
    henka_mesh* mesh;
    henka_result result;
    bool contract_ok;

    memset(&manager, 0, sizeof(manager));
    memset(entries, 0, sizeof(entries));
    memset(&engine, 0, sizeof(engine));
    memset(&fallback_mesh, 0, sizeof(fallback_mesh));
    engine.asset_base_path = "";
    engine.renderer = NULL;
    manager.engine = &engine;
    manager.fallback_mesh = &fallback_mesh;
    manager.mesh_entries = entries;
    manager.mesh_capacity = 1U;
    mesh = (henka_mesh*)1;

    result = henka_assets_load_obj_mesh(
        &manager,
        "assets/models/henka_marker.obj",
        &mesh);
    contract_ok = result == HENKA_ERROR_INVALID_ARGUMENT &&
        mesh == (henka_mesh*)1 && manager.mesh_count == 0U;
    if (manager.mesh_count > 0U)
    {
        henka_free(entries[0].display_name);
        henka_free(entries[0].source_path);
        henka_free(entries[0].key);
        memset(entries, 0, sizeof(entries));
        manager.mesh_count = 0U;
    }
    HENKA_TEST_ASSERT(contract_ok);

    mesh = (henka_mesh*)1;
    result = henka_assets_load_gltf_mesh(
        &manager,
        "assets/models/henka_marker.gltf",
        &mesh);
    contract_ok = result == HENKA_ERROR_INVALID_ARGUMENT &&
        mesh == (henka_mesh*)1 && manager.mesh_count == 0U;
    if (manager.mesh_count > 0U)
    {
        henka_free(entries[0].display_name);
        henka_free(entries[0].source_path);
        henka_free(entries[0].key);
        memset(entries, 0, sizeof(entries));
        manager.mesh_count = 0U;
    }
    HENKA_TEST_ASSERT(contract_ok);
}

static void henka_test_mesh_source_failure_requires_fallback(void)
{
    henka_asset_manager manager;
    henka_asset_mesh_entry entries[1];
    henka_engine engine;
    henka_mesh* mesh;

    memset(&manager, 0, sizeof(manager));
    memset(entries, 0, sizeof(entries));
    memset(&engine, 0, sizeof(engine));
    engine.asset_base_path = "";
    manager.engine = &engine;
    manager.mesh_entries = entries;
    manager.mesh_capacity = 1U;

    mesh = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_obj_mesh(
        &manager,
        "assets/models/henka-missing-fallback.obj",
        &mesh) == HENKA_ERROR_PLATFORM);
    HENKA_TEST_ASSERT(mesh == NULL);
    HENKA_TEST_ASSERT(manager.mesh_count == 0U);

    mesh = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_mesh(
        &manager,
        "assets/models/henka-missing-fallback.gltf",
        &mesh) == HENKA_ERROR_PLATFORM);
    HENKA_TEST_ASSERT(mesh == NULL);
    HENKA_TEST_ASSERT(manager.mesh_count == 0U);
}

static void henka_test_mesh_reimport_preserves_identity_and_transactionality(void)
{
    static const char obj_with_embedded_nul[] =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n"
        "\0"
        "f 1 2 3\n";
    static const char* obj_initial =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n";
    static const char* obj_updated =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n"
        "f 1 3 2\n";
    static const char* gltf_initial =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* gltf_updated =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}},"
        "{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* malformed = "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[";
    const char* obj_path = "build/test_tmp/reimport-mesh.obj";
    const char* gltf_path = "build/test_tmp/reimport-mesh.gltf";
    const char* fallback_obj_path = "build/test_tmp/reimport-fallback.obj";
    const char* fallback_gltf_path = "build/test_tmp/reimport-fallback.gltf";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_scene* scene = NULL;
    henka_entity obj_entity = HENKA_INVALID_ENTITY;
    henka_entity gltf_entity = HENKA_INVALID_ENTITY;
    henka_mesh* obj_mesh = NULL;
    henka_mesh* reloaded_obj_mesh = NULL;
    henka_mesh* gltf_mesh = NULL;
    henka_mesh* reloaded_gltf_mesh = NULL;
    henka_mesh* fallback_obj_mesh = NULL;
    henka_mesh* fallback_gltf_mesh = NULL;
    henka_mesh* retried_mesh = NULL;
    henka_mesh* scene_mesh = NULL;
    henka_asset_metadata metadata;
    uint64_t scene_revision_before_reload;

    config.application_name = "Henka Mesh Reimport Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    manager = henka_engine_get_asset_manager(engine);
    HENKA_TEST_ASSERT(manager != NULL);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_engine_set_scene(engine, scene) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_test_write_file(obj_path, obj_initial, strlen(obj_initial)));
    HENKA_TEST_ASSERT(henka_assets_load_obj_mesh(manager, obj_path, &obj_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(obj_mesh != NULL);
    HENKA_TEST_ASSERT(obj_mesh->vertex_count == 3);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(manager, obj_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);
    obj_entity = henka_scene_create_entity_named(scene, "OBJ Reimport Target");
    HENKA_TEST_ASSERT(obj_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, obj_entity, obj_mesh) == HENKA_SUCCESS);
    scene_revision_before_reload = henka_scene_get_render_revision(scene);

    HENKA_TEST_ASSERT(henka_test_write_file(obj_path, obj_updated, strlen(obj_updated)));
    HENKA_TEST_ASSERT(henka_assets_reload_obj_mesh(
        manager, obj_path, &reloaded_obj_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_obj_mesh == obj_mesh);
    HENKA_TEST_ASSERT(obj_mesh->vertex_count == 6);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, obj_entity, &scene_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_mesh == obj_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == scene_revision_before_reload);

    reloaded_obj_mesh = (henka_mesh*)1;
    HENKA_TEST_ASSERT(henka_test_write_file(
        obj_path, obj_with_embedded_nul, sizeof(obj_with_embedded_nul) - 1U));
    HENKA_TEST_ASSERT(henka_assets_reload_obj_mesh(
        manager, obj_path, &reloaded_obj_mesh) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_obj_mesh == NULL);
    HENKA_TEST_ASSERT(obj_mesh->vertex_count == 6);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, obj_entity, &scene_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_mesh == obj_mesh);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == scene_revision_before_reload);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(manager, obj_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);

    reloaded_obj_mesh = (henka_mesh*)1;
    HENKA_TEST_ASSERT(henka_test_write_file(obj_path, malformed, strlen(malformed)));
    HENKA_TEST_ASSERT(henka_assets_reload_obj_mesh(
        manager, obj_path, &reloaded_obj_mesh) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_obj_mesh == NULL);
    HENKA_TEST_ASSERT(obj_mesh->vertex_count == 6);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(manager, obj_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);

    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, gltf_initial, strlen(gltf_initial)));
    HENKA_TEST_ASSERT(henka_assets_load_gltf_mesh(manager, gltf_path, &gltf_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(gltf_mesh != NULL && gltf_mesh->vertex_count == 3);
    gltf_entity = henka_scene_create_entity_named(scene, "glTF Reimport Target");
    HENKA_TEST_ASSERT(gltf_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(scene, gltf_entity, gltf_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, gltf_updated, strlen(gltf_updated)));
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_mesh(
        manager, gltf_path, &reloaded_gltf_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_gltf_mesh == gltf_mesh);
    HENKA_TEST_ASSERT(gltf_mesh->vertex_count == 6);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, gltf_entity, &scene_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_mesh == gltf_mesh);

    reloaded_gltf_mesh = (henka_mesh*)1;
    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, malformed, strlen(malformed)));
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_mesh(
        manager, gltf_path, &reloaded_gltf_mesh) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_gltf_mesh == NULL);
    HENKA_TEST_ASSERT(gltf_mesh->vertex_count == 6);

    (void)remove(fallback_obj_path);
    fallback_obj_mesh = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_obj_mesh(
        manager, fallback_obj_path, &fallback_obj_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(fallback_obj_mesh != NULL);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata_for_path(
        manager, fallback_obj_path, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(henka_test_write_file(
        fallback_obj_path, obj_initial, strlen(obj_initial)));
    retried_mesh = NULL;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_obj_mesh(
        manager, fallback_obj_path, &retried_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(retried_mesh == fallback_obj_mesh);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        manager, retried_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);

    (void)remove(fallback_gltf_path);
    fallback_gltf_mesh = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_mesh(
        manager, fallback_gltf_path, &fallback_gltf_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(fallback_gltf_mesh != NULL);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata_for_path(
        manager, fallback_gltf_path, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(henka_test_write_file(
        fallback_gltf_path, gltf_initial, strlen(gltf_initial)));
    retried_mesh = NULL;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_gltf_mesh(
        manager, fallback_gltf_path, &retried_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(retried_mesh == fallback_gltf_mesh);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        manager, retried_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);

    (void)remove(obj_path);
    (void)remove(gltf_path);
    (void)remove(fallback_obj_path);
    (void)remove(fallback_gltf_path);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}

static void henka_test_mesh_fallback_retry_preserves_cached_identity(void)
{
    static const char* obj_initial =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n";
    static const char* obj_updated =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n"
        "f 1 3 2\n";
    static const char* gltf_initial =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* gltf_updated =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}},"
        "{\"attributes\":{\"POSITION\":0}}]}]}";
    const char* obj_path = "build/test_tmp/mesh-fallback-identity.obj";
    const char* obj_peer_path = "build/test_tmp/mesh-fallback-identity-peer.obj";
    const char* gltf_path = "build/test_tmp/mesh-fallback-identity.gltf";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_scene* scene = NULL;
    henka_entity obj_entity;
    henka_entity gltf_entity;
    henka_mesh* shared_fallback;
    henka_mesh* obj_mesh = NULL;
    henka_mesh* obj_again = NULL;
    henka_mesh* obj_peer = NULL;
    henka_mesh* gltf_mesh = NULL;
    henka_mesh* retried = NULL;
    henka_mesh* reloaded = NULL;
    henka_mesh* wrong_importer = NULL;
    henka_mesh* scene_mesh = NULL;
    henka_asset_metadata metadata;

    config.application_name = "Henka Mesh Fallback Identity Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    manager = henka_engine_get_asset_manager(engine);
    HENKA_TEST_ASSERT(manager != NULL);
    shared_fallback = henka_assets_get_fallback_mesh(manager);
    HENKA_TEST_ASSERT(shared_fallback != NULL);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);

    (void)remove(obj_path);
    (void)remove(obj_peer_path);
    (void)remove(gltf_path);

    HENKA_TEST_ASSERT(henka_assets_load_obj_mesh(
        manager, obj_path, &obj_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(obj_mesh != NULL && obj_mesh != shared_fallback);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        manager, obj_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(strcmp(metadata.source_path, obj_path) == 0);

    wrong_importer = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_mesh(
        manager, obj_path, &wrong_importer) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(wrong_importer == NULL);
    wrong_importer = NULL;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_gltf_mesh(
        manager, obj_path, &wrong_importer) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(wrong_importer == NULL);

    HENKA_TEST_ASSERT(henka_assets_load_obj_mesh(
        manager, "./build/test_tmp/mesh-fallback-identity.obj", &obj_again) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(obj_again == obj_mesh);

    HENKA_TEST_ASSERT(henka_assets_load_obj_mesh(
        manager, obj_peer_path, &obj_peer) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(obj_peer != NULL && obj_peer != obj_mesh && obj_peer != shared_fallback);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        manager, obj_peer, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback);
    HENKA_TEST_ASSERT(strcmp(metadata.source_path, obj_peer_path) == 0);

    obj_entity = henka_scene_create_entity_named(scene, "Recovered OBJ");
    HENKA_TEST_ASSERT(obj_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(
        scene, obj_entity, obj_mesh) == HENKA_SUCCESS);

    retried = (henka_mesh*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_obj_mesh(
        manager, obj_path, &retried) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(retried == NULL);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        manager, obj_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, obj_entity, &scene_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_mesh == obj_mesh);

    HENKA_TEST_ASSERT(henka_test_write_file(
        obj_path, obj_initial, strlen(obj_initial)));
    retried = NULL;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_obj_mesh(
        manager, obj_path, &retried) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(retried == obj_mesh);
    HENKA_TEST_ASSERT(obj_mesh->vertex_count == 3);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        manager, obj_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(strcmp(metadata.source_path, obj_path) == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, obj_entity, &scene_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_mesh == obj_mesh && scene_mesh->vertex_count == 3);
    wrong_importer = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_mesh(
        manager, obj_path, &wrong_importer) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(wrong_importer == NULL);
    wrong_importer = NULL;
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_mesh(
        manager, obj_path, &wrong_importer) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(wrong_importer == NULL);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        manager, obj_peer, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback);

    retried = (henka_mesh*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_obj_mesh(
        manager, obj_path, &retried) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(retried == NULL);

    HENKA_TEST_ASSERT(henka_test_write_file(
        obj_path, obj_updated, strlen(obj_updated)));
    reloaded = NULL;
    HENKA_TEST_ASSERT(henka_assets_reload_obj_mesh(
        manager, obj_path, &reloaded) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded == obj_mesh && obj_mesh->vertex_count == 6);

    HENKA_TEST_ASSERT(henka_assets_load_gltf_mesh(
        manager, gltf_path, &gltf_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(gltf_mesh != NULL && gltf_mesh != shared_fallback &&
        gltf_mesh != obj_peer && gltf_mesh != obj_mesh);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        manager, gltf_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback);
    HENKA_TEST_ASSERT(strcmp(metadata.source_path, gltf_path) == 0);

    wrong_importer = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_obj_mesh(
        manager, gltf_path, &wrong_importer) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(wrong_importer == NULL);
    wrong_importer = NULL;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_obj_mesh(
        manager, gltf_path, &wrong_importer) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(wrong_importer == NULL);

    gltf_entity = henka_scene_create_entity_named(scene, "Recovered glTF");
    HENKA_TEST_ASSERT(gltf_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_mesh(
        scene, gltf_entity, gltf_mesh) == HENKA_SUCCESS);

    retried = (henka_mesh*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_gltf_mesh(
        manager, gltf_path, &retried) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(retried == NULL);
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        manager, gltf_mesh, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback);

    HENKA_TEST_ASSERT(henka_test_write_file(
        gltf_path, gltf_initial, strlen(gltf_initial)));
    retried = NULL;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_gltf_mesh(
        manager, gltf_path, &retried) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(retried == gltf_mesh && gltf_mesh->vertex_count == 3);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(
        scene, gltf_entity, &scene_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_mesh == gltf_mesh && scene_mesh->vertex_count == 3);
    wrong_importer = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_obj_mesh(
        manager, gltf_path, &wrong_importer) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(wrong_importer == NULL);
    wrong_importer = NULL;
    HENKA_TEST_ASSERT(henka_assets_reload_obj_mesh(
        manager, gltf_path, &wrong_importer) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(wrong_importer == NULL);

    retried = (henka_mesh*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_gltf_mesh(
        manager, gltf_path, &retried) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(retried == NULL);

    HENKA_TEST_ASSERT(henka_test_write_file(
        gltf_path, gltf_updated, strlen(gltf_updated)));
    reloaded = NULL;
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_mesh(
        manager, gltf_path, &reloaded) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded == gltf_mesh && gltf_mesh->vertex_count == 6);

    (void)remove(obj_path);
    (void)remove(obj_peer_path);
    (void)remove(gltf_path);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}
/* A portable material's dependency is relative to the project, not the executable. */
static void henka_test_project_material_texture_root(void)
{
    const char* root = "build/test_tmp/project-texture-root";
    const char* relative = "root-only.ppm";
    const char* path = "build/test_tmp/project-texture-root/root-only.ppm";
    const char* peer_root = "build/test_tmp/project-texture-peer";
    const char* peer_path = "build/test_tmp/project-texture-peer/root-only.ppm";
    const char* retry_path = "build/test_tmp/project-texture-root/retry.ppm";
    const char* wrong_material_path = "build/test_tmp/project-texture-peer/wrong-root.material";
#if !defined(_WIN32)
    const char* alias_path = "build/test_tmp/project-texture-root/alias.ppm";
    bool owns_alias = false;
#endif
    const char* material_path = "build/test_tmp/project-texture-root/example.material";
    static const char ppm[] = "P6\n2 1\n255\n\xff\x00\x00\x00\xff\x00";
    static const char peer_ppm[] = "P6\n1 1\n255\n\x00\x00\xff";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_shader* shader = NULL;
    henka_material material = henka_material_default();
    henka_material loaded = henka_material_default();
    henka_material_asset* asset = NULL;
    henka_settings* settings = NULL;
    henka_asset_metadata metadata = {0};
    henka_texture_info info = {0};
    henka_texture* peer = NULL;
    henka_texture* same = NULL;
    henka_texture* fallback = NULL;
    henka_texture* replacement = NULL;
    henka_material_asset* reloaded_asset = NULL;
    const henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();
    bool success = false;
    const size_t allocation_count_before = henka_memory_get_allocation_count();
    config.application_name = "Project texture root regression";
    config.window_width = 320;
    config.window_height = 240;
    config.asset_base_path = ".";
    if (henka_path_ensure_parent_directory(path) != HENKA_SUCCESS ||
        !henka_test_write_file(path, ppm, sizeof(ppm) - 1U) ||
        henka_path_ensure_parent_directory(peer_path) != HENKA_SUCCESS ||
        !henka_test_write_file(peer_path, peer_ppm, sizeof(peer_ppm) - 1U) ||
        henka_engine_create(&config, &engine) != HENKA_SUCCESS)
        goto cleanup;
    manager = henka_engine_get_asset_manager(engine);
    if (!manager ||
        henka_assets_load_shader(manager, "assets/shaders/basic_lit.vert",
            "assets/shaders/basic_lit.frag", &shader) != HENKA_SUCCESS)
        goto cleanup;
    material.shader = shader;
    material.use_texture = true;
    if (henka_assets_load_texture(manager, "assets/textures/cube_albedo.png",
            &material.base_color_texture) != HENKA_SUCCESS)
        goto cleanup;
    /* The external consumer uses "." while the engine may use its absolute
     * executable directory. Equivalent roots must retain the original
     * engine texture pointer without admitting a different project's file. */
    {
        henka_texture* alias = NULL;
        henka_asset_metadata alias_metadata = {0};
        if (henka_assets_validate_project_texture_source(manager, "./.",
                material.base_color_texture) != HENKA_SUCCESS ||
            henka_assets_load_project_texture(manager, "./.",
                "assets/textures/cube_albedo.png", &descriptor, &alias) != HENKA_SUCCESS ||
            alias != material.base_color_texture ||
            henka_assets_get_texture_metadata(manager, alias, &alias_metadata) != HENKA_SUCCESS ||
            alias_metadata.source_root != NULL || !alias_metadata.loaded || alias_metadata.fallback)
            goto cleanup;
    }
    if (henka_assets_encode_native_material_settings(manager, &material, &settings) != HENKA_SUCCESS ||
        henka_settings_set_string(settings, "part.0.material.base_color_texture", relative) != HENKA_SUCCESS ||
        henka_settings_save_file(settings, material_path) != HENKA_SUCCESS)
        goto cleanup;
    if (henka_assets_load_native_material_asset(manager, root, "example.material", &material, &asset) != HENKA_SUCCESS ||
        henka_assets_get_material_asset_material(asset, &loaded) != HENKA_SUCCESS ||
        henka_assets_get_texture_metadata(manager, loaded.base_color_texture, &metadata) != HENKA_SUCCESS ||
        henka_texture_get_info(loaded.base_color_texture, &info) != HENKA_SUCCESS)
        goto cleanup;
    /* Converting a browser selection to a data slot must keep its project owner. */
    {
        henka_texture* normal = NULL;
        henka_texture* repeated = NULL;
        henka_asset_metadata selected = {0};
        henka_texture_info converted = {0};
        if (sandbox3d_resolve_material_texture_for_slot(manager, loaded.base_color_texture,
                HENKA_MATERIAL_TEXTURE_SLOT_NORMAL, &normal) != HENKA_SUCCESS ||
            !normal || normal == loaded.base_color_texture ||
            henka_assets_get_texture_metadata(manager, normal, &selected) != HENKA_SUCCESS ||
            !selected.loaded || selected.fallback || !selected.source_root ||
            strcmp(selected.source_root, root) != 0 ||
            henka_texture_get_info(normal, &converted) != HENKA_SUCCESS ||
            converted.width != 2 || converted.usage != HENKA_TEXTURE_USAGE_NORMAL ||
            converted.color_space != HENKA_TEXTURE_COLOR_SPACE_LINEAR ||
            sandbox3d_resolve_material_texture_for_slot(manager, loaded.base_color_texture,
                HENKA_MATERIAL_TEXTURE_SLOT_NORMAL, &repeated) != HENKA_SUCCESS || repeated != normal)
            goto cleanup;
    }
    if (!metadata.loaded || metadata.fallback || !metadata.source_root ||
        strcmp(metadata.source_root, root) != 0 ||
        strcmp(metadata.source_path, relative) != 0 || info.width != 2 || info.height != 1 ||
        henka_assets_load_project_texture(manager, peer_root, relative, &descriptor, &peer) != HENKA_SUCCESS ||
        peer == loaded.base_color_texture ||
        henka_assets_validate_project_texture_source(manager, peer_root, loaded.base_color_texture) == HENKA_SUCCESS ||
        henka_assets_validate_project_texture_source(manager, root, loaded.base_color_texture) != HENKA_SUCCESS ||
        henka_texture_get_info(peer, &info) != HENKA_SUCCESS || info.width != 1 ||
        henka_assets_load_project_texture(manager, root, "./root-only.ppm", &descriptor, &same) != HENKA_SUCCESS ||
        same != loaded.base_color_texture ||
        !henka_test_write_file(path, peer_ppm, sizeof(peer_ppm) - 1U) ||
        henka_assets_reload_texture_in_root(manager, root, relative, &descriptor, &replacement) != HENKA_SUCCESS ||
        replacement != same || henka_texture_get_info(same, &info) != HENKA_SUCCESS || info.width != 1 ||
        henka_assets_reload_native_material_asset(manager, "example.material", &reloaded_asset) != HENKA_SUCCESS ||
        reloaded_asset != asset ||
        henka_assets_get_material_asset_material(asset, &loaded) != HENKA_SUCCESS ||
        loaded.base_color_texture != same ||
        henka_assets_save_native_material_file(manager,root,"example.material",&loaded) != HENKA_SUCCESS ||
        henka_assets_save_native_material_file(manager,peer_root,"wrong-root.material",&loaded) == HENKA_SUCCESS ||
        !henka_test_file_is_absent(wrong_material_path))
        goto cleanup;
    {
        char alias_root[256];
        const int written = snprintf(alias_root, sizeof(alias_root), "%s/.", root);
        henka_texture* alias = NULL;
        if (written < 0 || (size_t)written >= sizeof(alias_root) ||
            henka_assets_load_project_texture(manager, alias_root, relative, &descriptor, &alias) != HENKA_SUCCESS ||
            alias != same ||
            henka_assets_validate_project_texture_source(manager, alias_root, same) != HENKA_SUCCESS)
            goto cleanup;
    }
    replacement = NULL;
    if (!henka_test_write_file(path, "bad", 3U) ||
        henka_assets_reload_texture_in_root(manager,root,relative,&descriptor,&replacement) == HENKA_SUCCESS ||
        replacement != NULL || henka_texture_get_info(same,&info) != HENKA_SUCCESS || info.width != 1)
        goto cleanup;
    if (henka_assets_load_texture_in_root(manager, root, "retry.ppm", &descriptor, &fallback) != HENKA_SUCCESS ||
        henka_assets_get_texture_metadata(manager, fallback, &metadata) != HENKA_SUCCESS ||
        !metadata.fallback || !henka_test_write_file(retry_path, ppm, sizeof(ppm) - 1U) ||
        sandbox3d_asset_browser_retry(manager, &metadata) != HENKA_SUCCESS ||
        henka_assets_get_texture_metadata(manager, fallback, &metadata) != HENKA_SUCCESS ||
        !metadata.loaded || metadata.fallback ||
        henka_texture_get_info(fallback, &info) != HENKA_SUCCESS || info.width != 2 ||
        henka_assets_load_project_texture(manager, root, "../root-only.ppm", &descriptor, &replacement) == HENKA_SUCCESS ||
        replacement != NULL)
        goto cleanup;
    {
        size_t peer_rows = 0U, root_rows = 0U;
        for (size_t i = 0U; i < henka_assets_get_metadata_count(manager); ++i)
        {
            henka_asset_metadata row;
            henka_texture* selected = NULL;
            if (henka_assets_get_metadata_at_index(manager,i,&row)!=HENKA_SUCCESS ||
                row.type!=HENKA_ASSET_TYPE_TEXTURE || !row.source_path ||
                strcmp(row.source_path,relative)!=0) continue;
            if (henka_assets_get_texture_at_metadata_index(manager,i,&selected)!=HENKA_SUCCESS)
                goto cleanup;
            if (selected==peer) ++peer_rows;
            if (selected==same) ++root_rows;
        }
        if (peer_rows!=1U || root_rows!=1U) goto cleanup;
    }
    replacement = NULL;
    if (remove(path)!=0 ||
        henka_assets_load_project_texture(manager,root,relative,&descriptor,&replacement)!=HENKA_SUCCESS ||
        replacement!=same)
        goto cleanup;
    /* A new descriptor is a new cache entry, not a new source owner. */
    {
        const henka_texture_descriptor data = henka_texture_descriptor_default_data();
        henka_texture* variant = NULL;
        henka_asset_metadata variant_meta = {0};
        if (henka_assets_load_project_texture(manager, root, "./root-only.ppm", &data, &variant) != HENKA_SUCCESS ||
            henka_assets_get_texture_metadata(manager, variant, &variant_meta) != HENKA_SUCCESS ||
            !variant_meta.fallback || !variant_meta.source_root || strcmp(variant_meta.source_root, root) != 0 ||
            !henka_test_write_file(path, ppm, sizeof(ppm) - 1U) ||
            sandbox3d_asset_browser_retry(manager, &variant_meta) != HENKA_SUCCESS ||
            henka_texture_get_info(variant, &info) != HENKA_SUCCESS || info.width != 2 ||
            henka_texture_get_info(peer, &info) != HENKA_SUCCESS || info.width != 1 ||
            remove(path) != 0)
            goto cleanup;
    }
#if !defined(_WIN32)
    replacement = NULL;
    if (symlink("../project-texture-peer/root-only.ppm",alias_path)!=0) goto cleanup;
    owns_alias = true;
    if (henka_assets_load_project_texture(manager,root,"alias.ppm",&descriptor,&replacement)==HENKA_SUCCESS ||
        replacement!=NULL) goto cleanup;
#endif
    success = true;
cleanup:
#if !defined(_WIN32)
    if (owns_alias) (void)unlink(alias_path);
#endif
    henka_settings_destroy(settings);
    henka_engine_destroy(engine);
    (void)remove(material_path);
    (void)remove(path);
    (void)remove(peer_path);
    (void)remove(retry_path);
    (void)remove(wrong_material_path);
    HENKA_TEST_ASSERT(success);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocation_count_before);
}

static void henka_test_texture_reimport_preserves_identity_and_transactionality(void)
{
    static const unsigned char bmp_initial[] =
    {
        0x42, 0x4d, 0x3a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00,
        0x28, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xff, 0x00
    };
    static const unsigned char bmp_updated[] =
    {
        0x42, 0x4d, 0x3e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00,
        0x28, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xff, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0x00
    };
    static const char malformed[] = "not an image";
    const char* path = "build/test_tmp/reimport-texture.bmp";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_texture_descriptor descriptor;
    henka_texture_descriptor normal_descriptor;
    henka_texture* texture = NULL;
    henka_texture* normal_texture = NULL;
    henka_texture* reloaded_texture = NULL;
    henka_texture* reloaded_normal_texture = NULL;
    henka_texture_info before_info;
    henka_texture_info after_info;
    henka_texture_info before_failure_info;
    henka_texture_info failed_info;
    henka_asset_metadata metadata;
    henka_texture_residency_diagnostics before_diagnostics;
    henka_texture_residency_diagnostics before_failure_diagnostics;
    henka_texture_residency_diagnostics failed_diagnostics;

    config.application_name = "Henka Texture Reimport Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    manager = henka_engine_get_asset_manager(engine);
    HENKA_TEST_ASSERT(manager != NULL);
    descriptor = henka_texture_descriptor_default_color();

    HENKA_TEST_ASSERT(henka_test_write_file(path, bmp_initial, sizeof(bmp_initial)));
    HENKA_TEST_ASSERT(henka_assets_load_texture_with_descriptor(
        manager, path, &descriptor, &texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(texture != NULL);
    HENKA_TEST_ASSERT(henka_texture_get_info(texture, &before_info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(before_info.width == 1 && before_info.height == 1);
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata(
        manager, texture, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
        manager, &before_diagnostics) == HENKA_SUCCESS);

    normal_descriptor = henka_texture_descriptor_default_normal();
    HENKA_TEST_ASSERT(henka_assets_load_texture_with_descriptor(
        manager, path, &normal_descriptor, &normal_texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(normal_texture != NULL && normal_texture != texture);
    {
        henka_texture* resolved_texture = NULL;
        henka_texture_info resolved_info;

        HENKA_TEST_ASSERT(sandbox3d_resolve_material_texture_for_slot(
            manager,
            texture,
            HENKA_MATERIAL_TEXTURE_SLOT_NORMAL,
            &resolved_texture) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(resolved_texture == normal_texture);
        HENKA_TEST_ASSERT(henka_texture_get_info(
            resolved_texture, &resolved_info) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(resolved_info.usage == HENKA_TEXTURE_USAGE_NORMAL);
        HENKA_TEST_ASSERT(sandbox3d_resolve_material_texture_for_slot(
            manager,
            texture,
            HENKA_MATERIAL_TEXTURE_SLOT_THICKNESS,
            &resolved_texture) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(resolved_texture != NULL);
        HENKA_TEST_ASSERT(henka_texture_get_info(
            resolved_texture, &resolved_info) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(resolved_info.usage == HENKA_TEXTURE_USAGE_GENERIC_DATA);
        resolved_texture = (henka_texture*)1;
        HENKA_TEST_ASSERT(sandbox3d_resolve_material_texture_for_slot(
            manager,
            texture,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_BASE_COLOR,
            &resolved_texture) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(resolved_texture == NULL);
    }
    HENKA_TEST_ASSERT(henka_assets_reload_texture_with_descriptor(
        manager, path, &normal_descriptor, &reloaded_normal_texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_normal_texture == normal_texture);

    HENKA_TEST_ASSERT(henka_test_write_file(path, bmp_updated, sizeof(bmp_updated)));
    HENKA_TEST_ASSERT(henka_assets_reload_texture_with_descriptor(
        manager, path, &descriptor, &reloaded_texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_texture == texture);
    HENKA_TEST_ASSERT(henka_texture_get_info(texture, &after_info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(after_info.width == 2 && after_info.height == 1);
    HENKA_TEST_ASSERT(after_info.source_byte_size == sizeof(bmp_updated));
    HENKA_TEST_ASSERT(after_info.content_revision > before_info.content_revision);
    HENKA_TEST_ASSERT(henka_assets_reload_texture(
        manager, path, &reloaded_texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_texture == texture);
    HENKA_TEST_ASSERT(henka_texture_get_info(
        texture, &before_failure_info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
        manager, &before_failure_diagnostics) == HENKA_SUCCESS);

    reloaded_texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_test_write_file(path, malformed, sizeof(malformed) - 1U));
    HENKA_TEST_ASSERT(henka_assets_reload_texture_with_descriptor(
        manager, path, &descriptor, &reloaded_texture) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_texture == NULL);
    HENKA_TEST_ASSERT(henka_texture_get_info(texture, &failed_info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(failed_info.width == before_failure_info.width);
    HENKA_TEST_ASSERT(failed_info.height == before_failure_info.height);
    HENKA_TEST_ASSERT(failed_info.source_byte_size == before_failure_info.source_byte_size);
    HENKA_TEST_ASSERT(failed_info.content_revision == before_failure_info.content_revision);
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata(
        manager, texture, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
        manager, &failed_diagnostics) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(failed_diagnostics.resident_bytes ==
        before_failure_diagnostics.resident_bytes);

    (void)remove(path);
    henka_engine_destroy(engine);
}

static void henka_test_descriptor_texture_fallback_retry_preserves_identity(void)
{
    static const unsigned char bmp_valid[] =
    {
        0x42, 0x4d, 0x3a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00,
        0x28, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0xff, 0x00, 0x00
    };
    static const char malformed[] = "not an image";
    const char* path = "build/test_tmp/retry-normal-fallback.bmp";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_texture_descriptor descriptor;
    henka_texture* texture = NULL;
    henka_texture* retried_texture = NULL;
    henka_texture_info before_info;
    henka_texture_info after_failure_info;
    henka_asset_metadata metadata;
    henka_texture_residency_diagnostics before_failure_diagnostics;
    henka_texture_residency_diagnostics after_failure_diagnostics;

    config.application_name = "Henka Descriptor Texture Retry Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    manager = henka_engine_get_asset_manager(engine);
    HENKA_TEST_ASSERT(manager != NULL);
    descriptor = henka_texture_descriptor_default_normal();

    (void)remove(path);
    HENKA_TEST_ASSERT(henka_assets_load_texture_with_descriptor(
        manager, path, &descriptor, &texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(texture != NULL);
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata(
        manager, texture, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(metadata.has_texture_descriptor);
    HENKA_TEST_ASSERT(metadata.texture_descriptor.usage == HENKA_TEXTURE_USAGE_NORMAL);
    HENKA_TEST_ASSERT(henka_texture_get_info(texture, &before_info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
        manager, &before_failure_diagnostics) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_test_write_file(
        path, malformed, sizeof(malformed) - 1U));
    retried_texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_texture_with_descriptor(
        manager, path, &descriptor, &retried_texture) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(retried_texture == NULL);
    HENKA_TEST_ASSERT(henka_texture_get_info(texture, &after_failure_info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(after_failure_info.width == before_info.width);
    HENKA_TEST_ASSERT(after_failure_info.height == before_info.height);
    HENKA_TEST_ASSERT(after_failure_info.source_byte_size == before_info.source_byte_size);
    HENKA_TEST_ASSERT(after_failure_info.content_revision == before_info.content_revision);
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata(
        manager, texture, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!metadata.loaded && metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(metadata.texture_descriptor.usage == HENKA_TEXTURE_USAGE_NORMAL);
    HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
        manager, &after_failure_diagnostics) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(after_failure_diagnostics.resident_bytes ==
        before_failure_diagnostics.resident_bytes);

    HENKA_TEST_ASSERT(henka_test_write_file(
        path, bmp_valid, sizeof(bmp_valid)));
    retried_texture = NULL;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_texture_with_descriptor(
        manager, path, &descriptor, &retried_texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(retried_texture == texture);
    HENKA_TEST_ASSERT(henka_texture_get_info(texture, &after_failure_info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(after_failure_info.width == 1 && after_failure_info.height == 1);
    HENKA_TEST_ASSERT(after_failure_info.source_byte_size == sizeof(bmp_valid));
    HENKA_TEST_ASSERT(after_failure_info.descriptor.usage == HENKA_TEXTURE_USAGE_NORMAL);
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata(
        manager, texture, &metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(metadata.loaded && !metadata.fallback && metadata.reload_supported);
    HENKA_TEST_ASSERT(metadata.texture_descriptor.usage == HENKA_TEXTURE_USAGE_NORMAL);

    retried_texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_texture_with_descriptor(
        manager, path, &descriptor, &retried_texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(retried_texture == NULL);

    (void)remove(path);
    henka_engine_destroy(engine);
}

static void henka_test_material_dependency_reimport_refreshes_real_scene_bindings(void)
{
    static const unsigned char bmp_a[] =
    {
        0x42, 0x4d, 0x3a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00,
        0x28, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0xff, 0x00, 0x00
    };
    static const unsigned char bmp_b[] =
    {
        0x42, 0x4d, 0x3a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00,
        0x28, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xff, 0x00, 0x00, 0x00
    };
    static const char* gltf_a =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"material-a.bmp\"}],"
        "\"textures\":[{\"source\":0}],"
        "\"materials\":[{\"name\":\"Material A\",\"pbrMetallicRoughness\":{"
        "\"baseColorFactor\":[0.9,0.2,0.1,1.0],\"baseColorTexture\":{\"index\":0},"
        "\"metallicFactor\":0.2,\"roughnessFactor\":0.4}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    static const char* gltf_b =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"material-b.bmp\"}],"
        "\"textures\":[{\"source\":0}],"
        "\"materials\":[{\"name\":\"Material B\",\"pbrMetallicRoughness\":{"
        "\"baseColorFactor\":[0.1,0.8,0.25,1.0],\"baseColorTexture\":{\"index\":0},"
        "\"metallicFactor\":0.75,\"roughnessFactor\":0.65}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    static const char* gltf_invalid_dependency =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"../outside-material.bmp\"}],"
        "\"textures\":[{\"source\":0}],"
        "\"materials\":[{\"name\":\"Missing Material\",\"pbrMetallicRoughness\":{"
        "\"baseColorTexture\":{\"index\":0}}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    static const char* gltf_embedded_decode_fallback =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"data:application/octet-stream;base64,AQID\"}],"
        "\"textures\":[{\"source\":0}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    const char* gltf_path = "build/test_tmp/material-dependency-reimport.gltf";
    const char* embedded_gltf_path = "build/test_tmp/material-embedded-fallback.gltf";
    const char* image_a_path = "build/test_tmp/material-a.bmp";
    const char* image_b_path = "build/test_tmp/material-b.bmp";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_shader* shader = NULL;
    henka_material_asset* asset = NULL;
    henka_material_asset* embedded_asset = NULL;
    henka_material_asset* reloaded_asset = NULL;
    henka_material material_a;
    henka_material embedded_material;
    henka_material material_b;
    henka_material material_after_failure;
    henka_material_dependency_info dependencies;
    henka_asset_metadata texture_metadata;
    henka_scene* scene = NULL;
    henka_entity entity;
    henka_material scene_material_before_failure;
    henka_material scene_material_after_failure;
    henka_texture* texture_a;
    henka_texture* texture_b;
    henka_texture* embedded_texture = NULL;
    henka_texture* retried_embedded_texture = (henka_texture*)1;
    uint64_t revision_before_failure;
    uint64_t scene_material_revision;
    size_t refreshed_count;
    size_t texture_count_before_failure;
    bool scene_material_overridden;

    config.application_name = "Henka Material Dependency Reimport Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    manager = henka_engine_get_asset_manager(engine);
    HENKA_TEST_ASSERT(manager != NULL);
    HENKA_TEST_ASSERT(henka_assets_load_shader(
        manager,
        "assets/shaders/basic_lit.vert",
        "assets/shaders/basic_lit.frag",
        &shader) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_write_file(
        embedded_gltf_path,
        gltf_embedded_decode_fallback,
        strlen(gltf_embedded_decode_fallback)));
    HENKA_TEST_ASSERT(henka_assets_load_gltf_material_asset(
        manager, embedded_gltf_path, shader, &embedded_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(embedded_asset != NULL);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_material(
        embedded_asset, &embedded_material) == HENKA_SUCCESS);
    embedded_texture = embedded_material.base_color_texture;
    HENKA_TEST_ASSERT(embedded_texture != NULL);
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata(
        manager, embedded_texture, &texture_metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!texture_metadata.loaded && texture_metadata.fallback);
    HENKA_TEST_ASSERT(!texture_metadata.reload_supported);
    HENKA_TEST_ASSERT(strstr(texture_metadata.source_path, "#embedded-") != NULL);
    HENKA_TEST_ASSERT(henka_assets_retry_failed_texture_with_descriptor(
        manager,
        texture_metadata.source_path,
        &texture_metadata.texture_descriptor,
        &retried_embedded_texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(retried_embedded_texture == NULL);

    HENKA_TEST_ASSERT(henka_test_write_file(image_a_path, bmp_a, sizeof(bmp_a)));
    HENKA_TEST_ASSERT(henka_test_write_file(image_b_path, bmp_b, sizeof(bmp_b)));
    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, gltf_a, strlen(gltf_a)));
    HENKA_TEST_ASSERT(henka_assets_load_gltf_material_asset(
        manager, gltf_path, shader, &asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(asset != NULL);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_material(
        asset, &material_a) == HENKA_SUCCESS);
    texture_a = material_a.base_color_texture;
    HENKA_TEST_ASSERT(texture_a != NULL);
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata(
        manager, texture_a, &texture_metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(
        texture_metadata.source_path,
        "build/test_tmp/material-a.bmp") == 0);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_dependencies(
        asset, &dependencies) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(dependencies.dependency_count == 1U);
    HENKA_TEST_ASSERT(dependencies.dependencies[0].texture == texture_a);

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Material Dependency Target");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_apply_material_asset(
        scene, entity, asset, material_a, asset->revision) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, gltf_b, strlen(gltf_b)));
    HENKA_TEST_ASSERT(henka_assets_reload_material_asset(
        manager, asset, &reloaded_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_asset == asset);
    HENKA_TEST_ASSERT(asset->revision == 2U);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_material(
        asset, &material_b) == HENKA_SUCCESS);
    texture_b = material_b.base_color_texture;
    HENKA_TEST_ASSERT(texture_b != NULL && texture_b != texture_a);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(material_b.base_color.x, 0.1f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(material_b.metallic, 0.75f, 0.0001f);
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata(
        manager, texture_b, &texture_metadata) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(
        texture_metadata.source_path,
        "build/test_tmp/material-b.bmp") == 0);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_dependencies(
        asset, &dependencies) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(dependencies.dependency_count == 1U);
    HENKA_TEST_ASSERT(dependencies.dependencies[0].texture == texture_b);

    refreshed_count = 0U;
    HENKA_TEST_ASSERT(henka_assets_refresh_scene_material_bindings(
        manager, scene, &refreshed_count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(refreshed_count == 1U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        scene, entity, &scene_material_before_failure) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_material_before_failure.base_color_texture == texture_b);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset_state(
        scene, entity, &scene_material_revision, &scene_material_overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_material_revision == asset->revision);
    HENKA_TEST_ASSERT(!scene_material_overridden);

    revision_before_failure = asset->revision;
    texture_count_before_failure = manager->texture_count;
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_material(
        asset, &material_after_failure) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        scene, entity, &scene_material_before_failure) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_write_file(
        gltf_path, gltf_invalid_dependency, strlen(gltf_invalid_dependency)));
    reloaded_asset = (henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_reload_material_asset(
        manager, asset, &reloaded_asset) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_asset == NULL);
    HENKA_TEST_ASSERT(asset->revision == revision_before_failure);
    HENKA_TEST_ASSERT(manager->texture_count == texture_count_before_failure);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_material(
        asset, &material_b) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_b.base_color_texture == material_after_failure.base_color_texture);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(material_b.base_color.x, material_after_failure.base_color.x, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        scene, entity, &scene_material_after_failure) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_material_after_failure.base_color_texture ==
        scene_material_before_failure.base_color_texture);

    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    (void)remove(gltf_path);
    (void)remove(embedded_gltf_path);
    (void)remove(image_a_path);
    (void)remove(image_b_path);
}

static void henka_test_file_backed_material_instance_refresh(void)
{
    static const unsigned char bmp_a[] =
    {
        0x42, 0x4d, 0x3a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00,
        0x28, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0xff, 0x00, 0x00
    };
    static const unsigned char bmp_b[] =
    {
        0x42, 0x4d, 0x3a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00,
        0x28, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xff, 0x00, 0x00, 0x00
    };
    static const char* gltf_a =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"material-instance-a.bmp\"}],"
        "\"textures\":[{\"source\":0}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{"
        "\"baseColorFactor\":[0.8,0.2,0.1,1.0],\"baseColorTexture\":{\"index\":0},"
        "\"roughnessFactor\":0.25}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    static const char* gltf_b =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"material-instance-b.bmp\"}],"
        "\"textures\":[{\"source\":0}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{"
        "\"baseColorFactor\":[0.1,0.7,0.9,1.0],\"baseColorTexture\":{\"index\":0},"
        "\"roughnessFactor\":0.65}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    const char* gltf_path = "build/test_tmp/material-instance-refresh.gltf";
    const char* image_a_path = "build/test_tmp/material-instance-a.bmp";
    const char* image_b_path = "build/test_tmp/material-instance-b.bmp";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_shader* shader = NULL;
    henka_material_asset* asset = NULL;
    henka_material_asset* reloaded_asset = NULL;
    henka_material_instance instance;
    henka_material material;
    henka_material_dependency_info dependencies;
    henka_scene* scene = NULL;
    henka_entity entity;
    henka_texture* texture_a;
    henka_texture* texture_b;
    uint64_t scene_revision_before_apply;
    uint64_t applied_revision;
    bool overridden;

    config.application_name = "Henka File Material Instance Refresh Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    manager = henka_engine_get_asset_manager(engine);
    HENKA_TEST_ASSERT(manager != NULL);
    HENKA_TEST_ASSERT(henka_assets_load_shader(
        manager,
        "assets/shaders/basic_lit.vert",
        "assets/shaders/basic_lit.frag",
        &shader) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_write_file(image_a_path, bmp_a, sizeof(bmp_a)));
    HENKA_TEST_ASSERT(henka_test_write_file(image_b_path, bmp_b, sizeof(bmp_b)));
    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, gltf_a, strlen(gltf_a)));
    HENKA_TEST_ASSERT(henka_assets_load_gltf_material_asset(
        manager, gltf_path, shader, &asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_material(
        asset, &material) == HENKA_SUCCESS);
    texture_a = material.base_color_texture;
    HENKA_TEST_ASSERT(texture_a != NULL);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "File Material Instance Target");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_assets_create_material_instance(asset, &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_float(
        &instance, HENKA_MATERIAL_INSTANCE_ROUGHNESS, 0.91f) == HENKA_SUCCESS);
    scene_revision_before_apply = henka_scene_get_render_revision(scene);
    HENKA_TEST_ASSERT(henka_assets_apply_material_instance_to_entity(
        &instance, scene, entity) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == scene_revision_before_apply + 1U);
    HENKA_TEST_ASSERT(henka_scene_get_material_asset_state(
        scene, entity, &applied_revision, &overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(applied_revision == 0U && overridden);

    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, gltf_b, strlen(gltf_b)));
    HENKA_TEST_ASSERT(henka_assets_reload_material_asset(
        manager, asset, &reloaded_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reloaded_asset == asset && asset->revision == 2U);
    HENKA_TEST_ASSERT(henka_assets_refresh_material_instance(&instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance.definition_revision == asset->revision);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(instance.material.base_color.x, 0.1f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(instance.material.base_color.y, 0.7f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(instance.material.roughness, 0.91f, 0.0001f);
    texture_b = instance.material.base_color_texture;
    HENKA_TEST_ASSERT(texture_b != NULL && texture_b != texture_a);
    HENKA_TEST_ASSERT(henka_assets_get_material_instance_dependencies(
        &instance, &dependencies) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(dependencies.definition_revision == asset->revision);
    HENKA_TEST_ASSERT(dependencies.dependency_count == 1U);
    HENKA_TEST_ASSERT(dependencies.dependencies[0].texture == texture_b);
    HENKA_TEST_ASSERT(henka_assets_apply_material_instance_to_entity(
        &instance, scene, entity) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        scene, entity, &material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(material.base_color.z, 0.9f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(material.roughness, 0.91f, 0.0001f);
    HENKA_TEST_ASSERT(material.base_color_texture == texture_b);

    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    (void)remove(gltf_path);
    (void)remove(image_a_path);
    (void)remove(image_b_path);
}

static void henka_test_texture_loader_preserves_nonempty_output(void)
{
    henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();
    henka_texture* texture = (henka_texture*)1;

    HENKA_TEST_ASSERT(henka_assets_load_texture(
        NULL,
        "assets/textures/white.png",
        &texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(texture == (henka_texture*)1);

    texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_assets_load_texture_with_descriptor(
        NULL,
        "assets/textures/white.png",
        &descriptor,
        &texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(texture == (henka_texture*)1);
}

static void henka_test_shader_and_audio_loaders_preserve_nonempty_output(void)
{
    henka_shader_contract_desc contract =
        henka_shader_contract_desc_default(HENKA_SHADER_CONTRACT_MATERIAL);
    henka_shader* shader = (henka_shader*)1;
    henka_audio_clip* clip = (henka_audio_clip*)1;
    henka_audio_stream* stream = (henka_audio_stream*)1;

    HENKA_TEST_ASSERT(henka_assets_load_shader(
        NULL,
        "assets/shaders/basic_lit.vert",
        "assets/shaders/basic_lit.frag",
        &shader) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(shader == (henka_shader*)1);

    shader = (henka_shader*)1;
    HENKA_TEST_ASSERT(henka_assets_load_shader_with_contract(
        NULL,
        "assets/shaders/basic_lit.vert",
        "assets/shaders/basic_lit.frag",
        &contract,
        &shader) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(shader == (henka_shader*)1);

    HENKA_TEST_ASSERT(henka_assets_load_audio_clip(
        NULL,
        "build/test_tmp/audio_manager.wav",
        &clip) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(clip == (henka_audio_clip*)1);

    HENKA_TEST_ASSERT(henka_assets_load_audio_stream(
        NULL,
        "build/test_tmp/audio_manager_stream.wav",
        &stream) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(stream == (henka_audio_stream*)1);
}


void henka_test_assets(void)
{
    henka_test_prefab_asset_manager_registration();
    henka_test_prefab_asset_manager_reload();
    henka_test_material_load_does_not_populate_mesh_cache();
    henka_test_runtime_material_cannot_reload_matching_gltf_path();
    henka_test_native_material_file_authority_and_reload();
    henka_test_project_material_texture_root();
    henka_test_native_material_missing_dependency_is_not_published();
    henka_test_material_dependency_failure_is_transactional();
    henka_test_gltf_scene_dependency_failure_is_transactional();
    henka_test_gltf_scene_extended_lights_are_transactional();
    henka_test_gltf_scene_instantiation_preserves_mutator_errors();
    henka_test_gltf_scene_instantiation_preserves_global_bindings();
    henka_test_gltf_scene_instantiation_revision_limit_is_transactional();
    henka_test_gltf_scene_material_partitions_survive_reimport();
    henka_test_real_gltf_scene_asset_production_path();
    henka_test_gltf_many_primitives_reload();
    henka_test_mesh_loader_preserves_nonempty_output();
    henka_test_mesh_source_failure_requires_fallback();
    henka_test_mesh_reimport_preserves_identity_and_transactionality();
    henka_test_mesh_fallback_retry_preserves_cached_identity();
    henka_test_texture_reimport_preserves_identity_and_transactionality();
    henka_test_descriptor_texture_fallback_retry_preserves_identity();
    henka_test_material_dependency_reimport_refreshes_real_scene_bindings();
    henka_test_file_backed_material_instance_refresh();
    henka_test_texture_loader_preserves_nonempty_output();
    henka_test_shader_and_audio_loaders_preserve_nonempty_output();
#if defined(HENKA_WITH_KTX2_TRANSCODER)
    HENKA_TEST_ASSERT(henka_asset_texture_path_is_ktx2("textures/albedo.Ktx2"));
    HENKA_TEST_ASSERT(henka_asset_texture_path_is_ktx2("textures/albedo.kTX2"));
    HENKA_TEST_ASSERT(!henka_asset_texture_path_is_ktx2("textures/albedo.ktx"));
    static const unsigned char malformed_ktx2[] =
        {0xABU, 0x4BU, 0x54U, 0x58U, 0x20U, 0x32U, 0x30U, 0xBBU, 0x0DU, 0x0AU, 0x1AU, 0x0AU};
    unsigned char* decoded_ktx2 = NULL;
    size_t decoded_ktx2_size = 0U;
    int decoded_ktx2_width = 0;
    int decoded_ktx2_height = 0;
    bool decoded_ktx2_is_srgb = false;
    HENKA_TEST_ASSERT(henka_ktx2_decode_rgba8(
        malformed_ktx2, sizeof(malformed_ktx2), &decoded_ktx2, &decoded_ktx2_size,
        &decoded_ktx2_width, &decoded_ktx2_height, &decoded_ktx2_is_srgb) == HENKA_ERROR_ASSET_SOURCE);
    HENKA_TEST_ASSERT(decoded_ktx2 == NULL && decoded_ktx2_size == 0U);

    {
        ktxTextureCreateInfo create_info;
        ktxTexture2* generated_texture = NULL;
        ktx_uint8_t* generated_bytes = NULL;
        ktx_size_t generated_size = 0U;
        unsigned char level_zero[64] = {0};
        unsigned char level_one[16] = {0};
        henka_ktx2_upload upload;

        memset(&create_info, 0, sizeof(create_info));
        create_info.vkFormat = 43U; /* VK_FORMAT_R8G8B8A8_SRGB */
        create_info.baseWidth = 4U;
        create_info.baseHeight = 4U;
        create_info.baseDepth = 1U;
        create_info.numDimensions = 2U;
        create_info.numLevels = 2U;
        create_info.numLayers = 1U;
        create_info.numFaces = 1U;
        HENKA_TEST_ASSERT(ktxTexture2_Create(
            &create_info,
            KTX_TEXTURE_CREATE_ALLOC_STORAGE,
            &generated_texture) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(generated_texture != NULL);
        HENKA_TEST_ASSERT(ktxTexture_SetImageFromMemory(
            ktxTexture(generated_texture), 0U, 0U, 0U,
            level_zero, sizeof(level_zero)) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(ktxTexture_SetImageFromMemory(
            ktxTexture(generated_texture), 1U, 0U, 0U,
            level_one, sizeof(level_one)) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(ktxTexture_WriteToMemory(
            ktxTexture(generated_texture), &generated_bytes, &generated_size) == KTX_SUCCESS);
        ktxTexture_Destroy(ktxTexture(generated_texture));
        generated_texture = NULL;
        memset(&upload, 0, sizeof(upload));
        HENKA_TEST_ASSERT(henka_ktx2_prepare_upload(
            generated_bytes,
            (size_t)generated_size,
            HENKA_TEXTURE_USAGE_COLOR,
            HENKA_TEXTURE_COLOR_SPACE_SRGB,
            0U,
            &upload) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!upload.compressed);
        HENKA_TEST_ASSERT(upload.level_count == 2U);
        HENKA_TEST_ASSERT(upload.total_level_count == 2U);
        HENKA_TEST_ASSERT(upload.width == 4 && upload.height == 4);
        HENKA_TEST_ASSERT(upload.levels[0].size == sizeof(level_zero));
        HENKA_TEST_ASSERT(upload.levels[1].size == sizeof(level_one));
        HENKA_TEST_ASSERT(upload.levels[1].width == 2 && upload.levels[1].height == 2);
        henka_ktx2_upload_dispose(&upload);
        memset(&upload, 0, sizeof(upload));
        HENKA_TEST_ASSERT(henka_ktx2_prepare_upload_with_mip_limit(
            generated_bytes,
            (size_t)generated_size,
            HENKA_TEXTURE_USAGE_COLOR,
            HENKA_TEXTURE_COLOR_SPACE_SRGB,
            0U,
            1U,
            &upload) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(upload.level_count == 1U && upload.total_level_count == 2U);
        HENKA_TEST_ASSERT(upload.data_size == sizeof(level_zero));
        HENKA_TEST_ASSERT(upload.levels[0].size == sizeof(level_zero));
        henka_ktx2_upload_dispose(&upload);
        memset(&upload, 0, sizeof(upload));
        HENKA_TEST_ASSERT(henka_ktx2_prepare_upload(
            generated_bytes,
            (size_t)generated_size,
            HENKA_TEXTURE_USAGE_COLOR,
            HENKA_TEXTURE_COLOR_SPACE_LINEAR,
            0U,
            &upload) == HENKA_ERROR_ASSET_SOURCE);
        HENKA_TEST_ASSERT(upload.data == NULL && upload.level_count == 0U);
        henka_ktx2_upload_dispose(&upload);
        free(generated_bytes);

        generated_bytes = NULL;
        memset(&create_info, 0, sizeof(create_info));
        create_info.vkFormat = 132U; /* VK_FORMAT_BC1_RGB_SRGB_BLOCK */
        create_info.baseWidth = 4U;
        create_info.baseHeight = 4U;
        create_info.baseDepth = 1U;
        create_info.numDimensions = 2U;
        create_info.numLevels = 2U;
        create_info.numLayers = 1U;
        create_info.numFaces = 1U;
        HENKA_TEST_ASSERT(ktxTexture2_Create(
            &create_info,
            KTX_TEXTURE_CREATE_ALLOC_STORAGE,
            &generated_texture) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(generated_texture != NULL);
        HENKA_TEST_ASSERT(ktxTexture_SetImageFromMemory(
            ktxTexture(generated_texture), 0U, 0U, 0U,
            level_one, 8U) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(ktxTexture_SetImageFromMemory(
            ktxTexture(generated_texture), 1U, 0U, 0U,
            level_one, 8U) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(ktxTexture_WriteToMemory(
            ktxTexture(generated_texture), &generated_bytes, &generated_size) == KTX_SUCCESS);
        ktxTexture_Destroy(ktxTexture(generated_texture));
        generated_texture = NULL;
        memset(&upload, 0, sizeof(upload));
        HENKA_TEST_ASSERT(henka_ktx2_prepare_upload(
            generated_bytes,
            (size_t)generated_size,
            HENKA_TEXTURE_USAGE_COLOR,
            HENKA_TEXTURE_COLOR_SPACE_SRGB,
            HENKA_KTX2_CAPABILITY_BC1_3,
            &upload) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(upload.compressed);
        HENKA_TEST_ASSERT(upload.format == HENKA_KTX2_GPU_FORMAT_BC1);
        HENKA_TEST_ASSERT(upload.level_count == 2U);
        HENKA_TEST_ASSERT(upload.levels[0].size == 8U && upload.levels[1].size == 8U);
        henka_ktx2_upload_dispose(&upload);
        memset(&upload, 0, sizeof(upload));
        HENKA_TEST_ASSERT(henka_ktx2_prepare_upload(
            generated_bytes,
            (size_t)generated_size,
            HENKA_TEXTURE_USAGE_COLOR,
            HENKA_TEXTURE_COLOR_SPACE_SRGB,
            0U,
            &upload) == HENKA_ERROR_ASSET_SOURCE);
        HENKA_TEST_ASSERT(upload.data == NULL && upload.level_count == 0U);
        free(generated_bytes);

        generated_bytes = NULL;
        memset(&create_info, 0, sizeof(create_info));
        create_info.vkFormat = 138U; /* VK_FORMAT_BC3_SRGB_BLOCK */
        create_info.baseWidth = 4U;
        create_info.baseHeight = 4U;
        create_info.baseDepth = 1U;
        create_info.numDimensions = 2U;
        create_info.numLevels = 1U;
        create_info.numLayers = 1U;
        create_info.numFaces = 1U;
        HENKA_TEST_ASSERT(ktxTexture2_Create(
            &create_info,
            KTX_TEXTURE_CREATE_ALLOC_STORAGE,
            &generated_texture) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(generated_texture != NULL);
        HENKA_TEST_ASSERT(ktxTexture_SetImageFromMemory(
            ktxTexture(generated_texture), 0U, 0U, 0U,
            level_zero, 16U) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(ktxTexture_WriteToMemory(
            ktxTexture(generated_texture), &generated_bytes, &generated_size) == KTX_SUCCESS);
        ktxTexture_Destroy(ktxTexture(generated_texture));
        generated_texture = NULL;
        memset(&upload, 0, sizeof(upload));
        HENKA_TEST_ASSERT(henka_ktx2_prepare_upload(
            generated_bytes,
            (size_t)generated_size,
            HENKA_TEXTURE_USAGE_COLOR,
            HENKA_TEXTURE_COLOR_SPACE_SRGB,
            HENKA_KTX2_CAPABILITY_BC1_3,
            &upload) == HENKA_ERROR_ASSET_SOURCE);
        henka_ktx2_upload_dispose(&upload);
        memset(&upload, 0, sizeof(upload));
        HENKA_TEST_ASSERT(henka_ktx2_prepare_upload(
            generated_bytes,
            (size_t)generated_size,
            HENKA_TEXTURE_USAGE_COLOR,
            HENKA_TEXTURE_COLOR_SPACE_SRGB,
            HENKA_KTX2_CAPABILITY_BC3,
            &upload) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(upload.compressed);
        HENKA_TEST_ASSERT(upload.format == HENKA_KTX2_GPU_FORMAT_BC3);
        HENKA_TEST_ASSERT(upload.level_count == 1U && upload.levels[0].size == 16U);
        henka_ktx2_upload_dispose(&upload);
        free(generated_bytes);

        generated_bytes = NULL;
        memset(&create_info, 0, sizeof(create_info));
        create_info.vkFormat = 134U; /* VK_FORMAT_BC1_RGBA_SRGB_BLOCK */
        create_info.baseWidth = 4U;
        create_info.baseHeight = 4U;
        create_info.baseDepth = 1U;
        create_info.numDimensions = 2U;
        create_info.numLevels = 1U;
        create_info.numLayers = 1U;
        create_info.numFaces = 1U;
        HENKA_TEST_ASSERT(ktxTexture2_Create(
            &create_info,
            KTX_TEXTURE_CREATE_ALLOC_STORAGE,
            &generated_texture) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(generated_texture != NULL);
        HENKA_TEST_ASSERT(ktxTexture_SetImageFromMemory(
            ktxTexture(generated_texture), 0U, 0U, 0U,
            level_one, 8U) == KTX_SUCCESS);
        HENKA_TEST_ASSERT(ktxTexture_WriteToMemory(
            ktxTexture(generated_texture), &generated_bytes, &generated_size) == KTX_SUCCESS);
        ktxTexture_Destroy(ktxTexture(generated_texture));
        generated_texture = NULL;
        memset(&upload, 0, sizeof(upload));
        HENKA_TEST_ASSERT(henka_ktx2_prepare_upload(
            generated_bytes,
            (size_t)generated_size,
            HENKA_TEXTURE_USAGE_COLOR,
            HENKA_TEXTURE_COLOR_SPACE_SRGB,
            HENKA_KTX2_CAPABILITY_BC1_3,
            &upload) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(upload.compressed && upload.is_srgb);
        HENKA_TEST_ASSERT(upload.format == HENKA_KTX2_GPU_FORMAT_BC1_RGBA);
        HENKA_TEST_ASSERT(upload.level_count == 1U && upload.levels[0].size == 8U);
        henka_ktx2_upload_dispose(&upload);
        free(generated_bytes);

        {
            const uint32_t eac_formats[] = {153U, 154U, 155U, 156U};
            const size_t eac_sizes[] = {8U, 8U, 16U, 16U};
            const bool eac_supported[] = {false, false, true, false};
            size_t eac_index;
            for (eac_index = 0U; eac_index < sizeof(eac_formats) / sizeof(eac_formats[0]); ++eac_index)
            {
                generated_bytes = NULL;
                memset(&create_info, 0, sizeof(create_info));
                create_info.vkFormat = eac_formats[eac_index];
                create_info.baseWidth = 4U;
                create_info.baseHeight = 4U;
                create_info.baseDepth = 1U;
                create_info.numDimensions = 2U;
                create_info.numLevels = 1U;
                create_info.numLayers = 1U;
                create_info.numFaces = 1U;
                HENKA_TEST_ASSERT(ktxTexture2_Create(
                    &create_info,
                    KTX_TEXTURE_CREATE_ALLOC_STORAGE,
                    &generated_texture) == KTX_SUCCESS);
                HENKA_TEST_ASSERT(generated_texture != NULL);
                HENKA_TEST_ASSERT(ktxTexture_SetImageFromMemory(
                    ktxTexture(generated_texture), 0U, 0U, 0U,
                    level_zero, eac_sizes[eac_index]) == KTX_SUCCESS);
                HENKA_TEST_ASSERT(ktxTexture_WriteToMemory(
                    ktxTexture(generated_texture), &generated_bytes, &generated_size) == KTX_SUCCESS);
                ktxTexture_Destroy(ktxTexture(generated_texture));
                generated_texture = NULL;
                memset(&upload, 0, sizeof(upload));
                HENKA_TEST_ASSERT((henka_ktx2_prepare_upload(
                    generated_bytes,
                    (size_t)generated_size,
                    eac_formats[eac_index] == 155U ?
                        HENKA_TEXTURE_USAGE_NORMAL : HENKA_TEXTURE_USAGE_GENERIC_DATA,
                    HENKA_TEXTURE_COLOR_SPACE_LINEAR,
                    HENKA_KTX2_CAPABILITY_ETC2,
                    &upload) == HENKA_SUCCESS) == eac_supported[eac_index]);
                if (eac_supported[eac_index])
                {
                    HENKA_TEST_ASSERT(upload.compressed);
                    HENKA_TEST_ASSERT(upload.format == HENKA_KTX2_GPU_FORMAT_ETC2_RG);
                    HENKA_TEST_ASSERT(upload.levels[0].size == eac_sizes[eac_index]);
                }
                henka_ktx2_upload_dispose(&upload);
                free(generated_bytes);
            }
        }
    }
#endif
    char* display_name;
    char display_name_source[] = "assets/textures/cube_albedo.png";
    char overlong_path[HENKA_MAX_ASSET_PATH_BYTES + 2U];
    char* canonical_key;
    char* canonical_key_variant;
    const char* invalid_asset_paths[] =
    {
        "../outside.obj",
        "assets/../outside.obj",
        "/assets/models/tree.obj",
        "\\Windows\\texture.png",
        "\\\\server\\share\\model.obj",
        "C:/assets/model.obj",
        "C:assets/model.obj",
        "\\\\?\\C:\\assets\\model.obj",
        "\\\\.\\C:\\assets\\model.obj",
        "file://assets/model.obj",
        "https://example.invalid/model.obj"
    };
    size_t invalid_path_index;
    henka_asset_manager manager;
    henka_asset_mesh_entry mesh_entries[2];
    henka_material_asset material_entry;
    henka_material_asset* material_entry_array[1];
    henka_asset_metadata metadata;
    henka_mesh* gltf_mesh;
    henka_material_asset* material_asset;
    henka_gltf_scene_asset* scene_asset;
    henka_gltf_scene_asset* scene_entry;
    henka_gltf_scene_asset* scene_entry_array[1];
    henka_material material;
    henka_material_instance material_instance;
    henka_material_dependency_info material_dependencies;
    henka_scene* material_scene;
    henka_scene* refresh_scene;
    henka_entity material_entity;
    henka_entity material_entity_peer;
    henka_entity refresh_entity;
    henka_material applied_material;
    henka_material peer_material;
    float peer_roughness_before;
    uint64_t material_revision;
    uint64_t material_scene_revision_before;
    uint64_t applied_material_asset_revision;
    bool applied_material_overridden;
    size_t processed_residency_requests;
    size_t cancelled_residency_requests;
    size_t refreshed_material_count;
    enum { stress_request_count = 129U };
    henka_asset_texture_entry texture_entries[stress_request_count];
    henka_texture stress_textures[stress_request_count];
    henka_mesh fallback_mesh;
    henka_mesh* mesh;
    char* resolved_path;
    henka_shader managed_shader;
    henka_shader alternate_shader;
    henka_texture fallback_texture;
    henka_texture transmission_texture;
    henka_texture thickness_texture;
    henka_texture priority_texture;
    henka_texture* texture;
    henka_texture* texture_alias;
    henka_texture* texture_replacement;
    henka_texture* stable_texture_identity;
    henka_engine fake_engine;
    henka_renderer fake_renderer;
    henka_asset_manager runtime_manager;
    henka_asset_texture_entry runtime_entries[1];
    henka_texture runtime_texture;
    henka_asset_manager runtime_material_manager;
    henka_material_asset* runtime_material_entries[1];
    henka_asset_shader_entry runtime_material_shader_entries[1];
    henka_asset_texture_entry runtime_material_texture_entries[1];
    henka_texture* adopted_runtime_texture;
    henka_texture* runtime_cache_lookup;
    size_t allocations_before_runtime;
    size_t allocations_before_alias;
    henka_asset_manager owner_manager;
    henka_gltf_scene_asset owner_scene;
    henka_model_scene_node owner_nodes[2] = {0};
    size_t owner_root_offsets[1] = {0};
    size_t owner_root_counts[1] = {0};
    int owner_roots[1] = {0};
    henka_mesh owner_meshes[2];
    henka_scene* owner_target;
    henka_entity owner_entities[2];
    size_t owner_entity_count;
    static const unsigned char one_pixel[] =
    {
        255U, 255U, 255U, 255U
    };

    HENKA_TEST_ASSERT(strcmp(henka_assets_get_type_label(HENKA_ASSET_TYPE_SHADER), "Shader") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_assets_get_type_label(HENKA_ASSET_TYPE_TEXTURE), "Texture") == 0);
    gltf_mesh = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_mesh(NULL, "assets/models/sample.gltf", &gltf_mesh) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(gltf_mesh == NULL);
    gltf_mesh = (henka_mesh*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_gltf_mesh(NULL, "assets/models/sample.gltf", &gltf_mesh) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(gltf_mesh == NULL);
    HENKA_TEST_ASSERT(strcmp(henka_assets_get_type_label(HENKA_ASSET_TYPE_MESH), "Mesh") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_assets_get_type_label(HENKA_ASSET_TYPE_MATERIAL), "Material") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_assets_get_type_label(HENKA_ASSET_TYPE_GLTF_SCENE), "glTF Scene") == 0);
    material_asset = (henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_material_asset(
        NULL, "assets/models/sample.gltf", NULL, &material_asset) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(material_asset == (henka_material_asset*)1);
    {
        henka_mesh* composite_mesh = (henka_mesh*)1;
        henka_material composite_material = henka_material_default();
        composite_material.shader = &managed_shader;
        HENKA_TEST_ASSERT(henka_assets_load_gltf_mesh_with_material(
            NULL,
            "assets/models/sample.gltf",
            &managed_shader,
            &composite_mesh,
            &composite_material) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(composite_mesh == (henka_mesh*)1);
        HENKA_TEST_ASSERT(composite_material.shader == &managed_shader);
        HENKA_TEST_ASSERT(composite_material.roughness == henka_material_default().roughness);
    }
    material_asset = (henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_material_asset(
        NULL, "assets/models/sample.gltf", &material_asset) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(material_asset == NULL);
    material = henka_material_default();
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_material(NULL, &material) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(material.shader == NULL);
    scene_asset = (henka_gltf_scene_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_scene_asset(
        NULL, "assets/models/sample.gltf", NULL, &scene_asset) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(scene_asset == (henka_gltf_scene_asset*)1);
    scene_asset = (henka_gltf_scene_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_scene_asset(
        NULL, "assets/models/sample.gltf", &scene_asset) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(scene_asset == NULL);
    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(
        NULL, NULL, NULL, NULL, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    memset(&owner_manager, 0, sizeof(owner_manager));
    memset(&owner_scene, 0, sizeof(owner_scene));
    memset(owner_meshes, 0, sizeof(owner_meshes));
    owner_scene.shader = &managed_shader;
    owner_scene.data.nodes = owner_nodes;
    owner_scene.data.scene_root_offsets = owner_root_offsets;
    owner_scene.data.scene_root_counts = owner_root_counts;
    owner_scene.data.scene_root_nodes = owner_roots;
    owner_scene.data.scene_count = 1U;
    owner_scene.data.active_scene_index = 0U;
    owner_scene.data.scene_root_counts[0] = 1U;
    owner_scene.data.scene_root_nodes[0] = 0;
    owner_scene.data.node_count = 2U;
    owner_scene.data.nodes[0].name = "Imported Root";
    owner_scene.data.nodes[0].parent_index = -1;
    owner_scene.data.nodes[0].mesh_index = 0;
    owner_scene.data.nodes[0].world_transform = henka_transform_identity();
    owner_scene.data.nodes[1].name = "Imported Child";
    owner_scene.data.nodes[1].parent_index = 0;
    owner_scene.data.nodes[1].mesh_index = 1;
    owner_scene.data.nodes[1].world_transform = henka_transform_identity();
    henka_model_scene_primitive owner_primitives[2] = {0};
    henka_mesh* owner_primitive_meshes[2] = {NULL};
    owner_scene.data.primitives = owner_primitives;
    owner_scene.primitive_meshes = owner_primitive_meshes;
    owner_scene.data.primitive_count = 2U;
    owner_scene.data.primitives[0].mesh_index = 0U;
    owner_scene.data.primitives[1].mesh_index = 1U;
    owner_scene.data.primitives[0].material_index = -1;
    owner_scene.data.primitives[1].material_index = -1;
    owner_scene.primitive_meshes[0] = &owner_meshes[0];
    owner_scene.primitive_meshes[1] = &owner_meshes[1];
    owner_target = NULL;
    HENKA_TEST_ASSERT(henka_scene_create(&owner_target) == HENKA_SUCCESS);
    owner_entity_count = 0U;
    HENKA_TEST_ASSERT(henka_assets_instantiate_gltf_scene(
        &owner_manager,
        &owner_scene,
        owner_target,
        "Owner Test ",
        &owner_entity_count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(owner_entity_count == 2U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(owner_target, 0U) != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(owner_target, 1U) != HENKA_INVALID_ENTITY);
    owner_entities[0] = henka_scene_get_entity_at_index(owner_target, 0U);
    owner_entities[1] = henka_scene_get_entity_at_index(owner_target, 1U);
    {
        henka_material fallback;
        size_t index;
        for (index = 0U; index < 2U; ++index)
        {
            HENKA_TEST_ASSERT(henka_scene_get_entity_material(
                owner_target, owner_entities[index], &fallback) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(fallback.metallic == 1.0f && fallback.roughness == 1.0f);
            HENKA_TEST_ASSERT(fallback.emissive_strength == 1.0f &&
                fallback.emissive_color.x == 0.0f && fallback.emissive_color.y == 0.0f &&
                fallback.emissive_color.z == 0.0f);
        }
    }
    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(
        owner_target, owner_entities[0], &owner_entities[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(
        owner_target, owner_entities[1], &owner_entities[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(owner_entities[0] == owner_entities[1]);
    henka_scene_destroy(owner_target);
    HENKA_TEST_ASSERT(henka_assets_get_metadata_count(NULL) == 0U);

    display_name = henka_asset_copy_display_name(display_name_source);
    HENKA_TEST_ASSERT(display_name != NULL);
    HENKA_TEST_ASSERT(strcmp(display_name, "cube_albedo.png") == 0);
    display_name_source[0] = 'X';
    HENKA_TEST_ASSERT(strcmp(display_name, "cube_albedo.png") == 0);
    henka_free(display_name);

    memset(overlong_path, 'a', sizeof(overlong_path));
    overlong_path[sizeof(overlong_path) - 1U] = '\0';
    HENKA_TEST_ASSERT(henka_asset_copy_display_name(overlong_path) == NULL);

    canonical_key = NULL;
    HENKA_TEST_ASSERT(henka_assets_make_canonical_key(
        "assets\\textures\\.\\cube_albedo.png",
        &canonical_key) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(
        canonical_key,
        "assets/textures/cube_albedo.png") == 0);
    henka_free(canonical_key);

    canonical_key = NULL;
    canonical_key_variant = NULL;
    HENKA_TEST_ASSERT(henka_assets_make_canonical_key(
        "Assets//Textures///Cube_Albedo.PNG",
        &canonical_key) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_make_canonical_key(
        "Assets\\Textures\\.\\Cube_Albedo.PNG",
        &canonical_key_variant) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(canonical_key, canonical_key_variant) == 0);
    henka_free(canonical_key_variant);
    canonical_key_variant = NULL;
    HENKA_TEST_ASSERT(henka_assets_make_canonical_key(
        "assets/textures/cube_albedo.png",
        &canonical_key_variant) == HENKA_SUCCESS);
#if defined(_WIN32)
    HENKA_TEST_ASSERT(strcmp(
        canonical_key,
        "assets/textures/cube_albedo.png") == 0);
    HENKA_TEST_ASSERT(strcmp(canonical_key, canonical_key_variant) == 0);
#else
    HENKA_TEST_ASSERT(strcmp(
        canonical_key,
        "Assets/Textures/Cube_Albedo.PNG") == 0);
    HENKA_TEST_ASSERT(strcmp(canonical_key, canonical_key_variant) != 0);
#endif
    henka_free(canonical_key_variant);
    henka_free(canonical_key);

    for (invalid_path_index = 0U;
        invalid_path_index < sizeof(invalid_asset_paths) / sizeof(invalid_asset_paths[0]);
        ++invalid_path_index)
    {
        canonical_key = (char*)1;
        HENKA_TEST_ASSERT(henka_assets_make_canonical_key(
            invalid_asset_paths[invalid_path_index],
            &canonical_key) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(canonical_key == NULL);
    }

    mesh = (henka_mesh*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_obj_mesh(NULL, "assets/models/missing.obj", &mesh) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(mesh == NULL);
    HENKA_TEST_ASSERT(henka_assets_retry_failed_obj_mesh(NULL, NULL, &mesh) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_assets_retry_failed_obj_mesh(NULL, "assets/models/missing.obj", NULL) == HENKA_ERROR_INVALID_ARGUMENT);

    texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_texture(
        NULL,
        "assets/textures/missing.png",
        &texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(texture == NULL);
    HENKA_TEST_ASSERT(henka_assets_retry_failed_texture(
        NULL,
        "assets/textures/missing.png",
        NULL) == HENKA_ERROR_INVALID_ARGUMENT);

    texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_texture_create_from_rgba8(
        NULL,
        1,
        1,
        one_pixel,
        &texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(texture == NULL);

    texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_renderer_create_texture_from_rgba8(
        NULL,
        1,
        1,
        one_pixel,
        &texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(texture == NULL);

    memset(&fake_renderer, 0, sizeof(fake_renderer));
    memset(&fallback_texture, 0, sizeof(fallback_texture));
    fallback_texture.renderer = &fake_renderer;
    fallback_texture.backend_data = (void*)1;
    fallback_texture.owns_backend = true;
    fallback_texture.width = 2;
    fallback_texture.height = 2;

    memset(&runtime_manager, 0, sizeof(runtime_manager));
    memset(&runtime_entries, 0, sizeof(runtime_entries));
    memset(&runtime_texture, 0, sizeof(runtime_texture));
    runtime_texture.renderer = &fake_renderer;
    runtime_texture.backend_data = (void*)3;
    runtime_texture.owns_backend = true;
    runtime_texture.width = 4;
    runtime_texture.height = 2;
    runtime_texture.descriptor = henka_texture_descriptor_default_data();
    runtime_texture.resident_gpu_bytes = 128U;
    runtime_texture.resident_mip_count = 1U;
    runtime_texture.mip_count = 1U;
    runtime_texture.content_revision = 1U;
    runtime_manager.texture_entries = runtime_entries;
    runtime_manager.texture_capacity = 1U;
    allocations_before_runtime = henka_memory_get_allocation_count();
    adopted_runtime_texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_assets_adopt_runtime_texture(
        &runtime_manager,
        "runtime\\environment\\studio",
        &runtime_texture,
        &adopted_runtime_texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(adopted_runtime_texture == &runtime_texture);
    HENKA_TEST_ASSERT(runtime_texture.asset_manager_owned);
    HENKA_TEST_ASSERT(runtime_manager.texture_count == 1U);
    HENKA_TEST_ASSERT(runtime_manager.texture_resident_bytes == 128U);
    HENKA_TEST_ASSERT(!runtime_entries[0].metadata.reload_supported);
    HENKA_TEST_ASSERT(strcmp(
        runtime_entries[0].metadata.source_path,
        "runtime/environment/studio") == 0);
    runtime_cache_lookup = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_texture_with_descriptor(
        &runtime_manager,
        "runtime/environment/studio",
        &runtime_texture.descriptor,
        &runtime_cache_lookup) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(runtime_cache_lookup == &runtime_texture);
    runtime_cache_lookup = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_texture(
        &runtime_manager,
        "runtime/environment/studio",
        &runtime_cache_lookup) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(runtime_cache_lookup == &runtime_texture);
    adopted_runtime_texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_assets_adopt_runtime_texture(
        &runtime_manager,
        "runtime/environment/studio",
        &runtime_texture,
        &adopted_runtime_texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(adopted_runtime_texture == NULL);
    runtime_manager.texture_residency_budget_bytes = 64U;
    runtime_texture.asset_manager_owned = false;
    runtime_texture.backend_data = (void*)4;
    runtime_texture.owns_backend = true;
    adopted_runtime_texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_assets_adopt_runtime_texture(
        &runtime_manager,
        "runtime/environment/too-large",
        &runtime_texture,
        &adopted_runtime_texture) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(adopted_runtime_texture == NULL);
    HENKA_TEST_ASSERT(runtime_manager.texture_budget_rejection_count == 1U);
    runtime_texture.backend_data = NULL;
    runtime_texture.owns_backend = false;
    runtime_texture.asset_manager_owned = false;
    henka_free(runtime_entries[0].key);
    henka_free(runtime_entries[0].source_path);
    henka_free(runtime_entries[0].display_name);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before_runtime);

    runtime_manager.texture_count = 0;
    runtime_manager.texture_resident_bytes = 0;
    runtime_manager.texture_residency_budget_bytes = 0;
    runtime_texture.backend_data = (void*)5;
    runtime_texture.owns_backend = true;
    unsigned char recipe[] = {1, 2, 3};
    const void* saved_recipe = NULL;
    size_t saved_size = 0;
    HENKA_TEST_ASSERT(henka_assets_adopt_runtime_texture_with_recipe(
        &runtime_manager, "runtime/paint", &runtime_texture, recipe, sizeof(recipe),
        &adopted_runtime_texture) == HENKA_SUCCESS);
    recipe[1] = 0;
    HENKA_TEST_ASSERT(henka_assets_get_runtime_texture_recipe(
        &runtime_manager, &runtime_texture, &saved_recipe, &saved_size) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(saved_recipe && saved_size == sizeof(recipe) &&
        ((const unsigned char*)saved_recipe)[1] == 2);
    henka_free(runtime_entries[0].runtime_recipe);
    henka_free(runtime_entries[0].key);
    henka_free(runtime_entries[0].source_path);
    henka_free(runtime_entries[0].display_name);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before_runtime);

    allocations_before_alias =
        henka_memory_get_allocation_count();
    texture_alias = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_texture_create_borrowed_alias(
        &fallback_texture,
        &texture_alias) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(texture_alias != NULL);
    HENKA_TEST_ASSERT(texture_alias != &fallback_texture);
    HENKA_TEST_ASSERT(texture_alias->backend_data ==
        fallback_texture.backend_data);
    HENKA_TEST_ASSERT(!texture_alias->owns_backend);
    HENKA_TEST_ASSERT(texture_alias->width == 2);
    HENKA_TEST_ASSERT(texture_alias->height == 2);

    texture_replacement = henka_calloc(
        1U,
        sizeof(*texture_replacement));
    HENKA_TEST_ASSERT(texture_replacement != NULL);
    texture_replacement->renderer = &fake_renderer;
    texture_replacement->backend_data = (void*)2;
    texture_replacement->owns_backend = true;
    texture_replacement->width = 8;
    texture_replacement->height = 4;
    stable_texture_identity = texture_alias;
    HENKA_TEST_ASSERT(henka_texture_adopt_owned_payload(
        texture_alias,
        texture_replacement) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(texture_alias ==
        stable_texture_identity);
    HENKA_TEST_ASSERT(texture_alias->backend_data ==
        (void*)2);
    HENKA_TEST_ASSERT(texture_alias->owns_backend);
    HENKA_TEST_ASSERT(texture_alias->width == 8);
    HENKA_TEST_ASSERT(texture_alias->height == 4);

    texture_alias->backend_data = NULL;
    texture_alias->owns_backend = false;
    henka_texture_destroy_owned(texture_alias);
    HENKA_TEST_ASSERT(
        henka_memory_get_allocation_count() ==
        allocations_before_alias);

    memset(&metadata, 0x5a, sizeof(metadata));
    HENKA_TEST_ASSERT(henka_assets_get_metadata_at_index(
        NULL,
        0U,
        &metadata) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(metadata.type == HENKA_ASSET_TYPE_UNKNOWN);
    HENKA_TEST_ASSERT(metadata.source_path == NULL);
    HENKA_TEST_ASSERT(!metadata.loaded);
    HENKA_TEST_ASSERT(!metadata.reload_supported);

    memset(&manager, 0, sizeof(manager));
    memset(&fallback_texture, 0, sizeof(fallback_texture));
    memset(&priority_texture, 0, sizeof(priority_texture));
    memset(&fallback_mesh, 0, sizeof(fallback_mesh));
    fallback_texture.backend_data = (void*)1;
    fallback_texture.width = 2;
    fallback_texture.height = 2;
    priority_texture.backend_data = (void*)2;
    priority_texture.width = 2;
    priority_texture.height = 2;
    memset(texture_entries, 0, sizeof(texture_entries));
    memset(mesh_entries, 0, sizeof(mesh_entries));
    manager.error_texture = &fallback_texture;
    manager.fallback_mesh = &fallback_mesh;
    manager.texture_entries = texture_entries;
    manager.texture_count = 2U;
    manager.mesh_entries = mesh_entries;
    manager.mesh_count = 2U;
    texture_entries[0].key = "assets/textures/a.png";
    texture_entries[0].source_path = "assets/textures/a.png";
    texture_entries[0].texture = &fallback_texture;
    texture_entries[0].metadata.type = HENKA_ASSET_TYPE_TEXTURE;
    texture_entries[0].metadata.source_path = texture_entries[0].key;
    texture_entries[0].metadata.fallback = true;
    texture_entries[1].key = "assets/textures/b.png";
    texture_entries[1].source_path = "Assets/Textures/B.png";
    texture_entries[1].texture = &priority_texture;
    texture_entries[1].metadata.type = HENKA_ASSET_TYPE_TEXTURE;
    texture_entries[1].metadata.source_path = texture_entries[1].source_path;
    texture_entries[1].metadata.fallback = true;
    HENKA_TEST_ASSERT(henka_assets_pin_texture_for_residency_frame(
        &manager, &fallback_texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_assets_begin_texture_residency_frame(
        &manager, 7U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_pin_texture_for_residency_frame(
        &manager, &fallback_texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(texture_entries[0].residency_last_used_frame == 7U);
    {
        henka_texture_residency_diagnostics residency;
        HENKA_TEST_ASSERT(henka_assets_set_texture_residency_budget(
            NULL, 1024U) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
            &manager, &residency) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(residency.managed_texture_count == 2U);
        HENKA_TEST_ASSERT(residency.fallback_texture_count == 2U);
        HENKA_TEST_ASSERT(residency.pinned_texture_count == 1U);
        HENKA_TEST_ASSERT(residency.pinned_bytes == 0U);
        HENKA_TEST_ASSERT(residency.resident_bytes == 0U);
        HENKA_TEST_ASSERT(residency.failed_bytes == 0U);
        HENKA_TEST_ASSERT(residency.unknown_failed_request_count == 0U);
        HENKA_TEST_ASSERT(residency.progression_mode ==
            HENKA_TEXTURE_RESIDENCY_PROGRESS_SYNCHRONOUS_MAIN_THREAD);
        HENKA_TEST_ASSERT(henka_assets_set_texture_residency_budget(
            &manager, 1024U) == HENKA_SUCCESS);
        manager.texture_resident_bytes = 2048U;
        HENKA_TEST_ASSERT(henka_assets_set_texture_residency_budget(
            &manager, 1024U) == HENKA_ERROR_LIMIT);
        HENKA_TEST_ASSERT(henka_assets_set_texture_residency_budget(
            &manager, 0U) == HENKA_SUCCESS);
        manager.texture_resident_bytes = 0U;
        {
            size_t evicted_texture_count = 123U;
            HENKA_TEST_ASSERT(henka_assets_trim_texture_residency(
                NULL, 1024U, 0U, &evicted_texture_count) == HENKA_ERROR_INVALID_ARGUMENT);
            HENKA_TEST_ASSERT(henka_assets_trim_texture_residency(
                &manager, 1024U, 0U, &evicted_texture_count) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(evicted_texture_count == 0U);
            HENKA_TEST_ASSERT(henka_assets_enforce_texture_residency_budget(
                &manager, 0U, &evicted_texture_count) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(evicted_texture_count == 0U);
            HENKA_TEST_ASSERT(henka_assets_enforce_texture_residency_budget(
                NULL, 0U, &evicted_texture_count) == HENKA_ERROR_INVALID_ARGUMENT);
        }
    }
    HENKA_TEST_ASSERT(henka_assets_begin_texture_residency_frame(
        &manager, 8U) == HENKA_SUCCESS);
    {
        henka_texture_residency_diagnostics residency;
        HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
            &manager, &residency) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(residency.pinned_texture_count == 0U);
    }
    HENKA_TEST_ASSERT(henka_assets_begin_texture_residency_frame(
        &manager, 9U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_pin_texture_for_residency_frame(
        &manager, &fallback_texture) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_end_texture_residency_frame(
        &manager) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_end_texture_residency_frame(
        &manager) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_pin_texture_for_residency_frame(
        &manager, &fallback_texture) == HENKA_ERROR_INVALID_ARGUMENT);
    {
        henka_texture_residency_diagnostics residency;
        HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
            &manager, &residency) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(residency.pinned_texture_count == 0U);
    }
    mesh_entries[0].key = "assets/models/a.obj";
    mesh_entries[0].source_path = "Assets/Models/A.obj";
    mesh_entries[0].mesh = &fallback_mesh;
    mesh_entries[0].metadata.type = HENKA_ASSET_TYPE_MESH;
    mesh_entries[0].metadata.source_path = mesh_entries[0].source_path;
    mesh_entries[0].metadata.fallback = true;
    mesh_entries[1].key = "assets/models/b.obj";
    mesh_entries[1].source_path = "assets/models/b.obj";
    mesh_entries[1].mesh = &fallback_mesh;
    mesh_entries[1].metadata.type = HENKA_ASSET_TYPE_MESH;
    mesh_entries[1].metadata.source_path = mesh_entries[1].key;
    mesh_entries[1].metadata.fallback = true;

    memset(&metadata, 0x5a, sizeof(metadata));
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata(
        &manager,
        &fallback_texture,
        &metadata) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(metadata.source_path == NULL);
#if defined(_WIN32)
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata_for_path(
        &manager,
        "ASSETS\\textures\\.\\B.PNG",
        &metadata) == HENKA_SUCCESS);
#else
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata_for_path(
        &manager,
        "assets\\textures\\.\\b.png",
        &metadata) == HENKA_SUCCESS);
#endif
    HENKA_TEST_ASSERT(strcmp(
        metadata.source_path,
        "Assets/Textures/B.png") == 0);

    memset(&fake_engine, 0, sizeof(fake_engine));
    fake_engine.renderer = NULL;
    fake_engine.asset_base_path = "";
    manager.engine = &fake_engine;
    texture_entries[0].metadata.fallback = false;
    texture_entries[0].owns_texture = true;
    texture_entries[0].resident_gpu_bytes = 1U;
    manager.texture_resident_bytes = 1U;
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request(
        &manager, &fallback_texture, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request(
        &manager, &fallback_texture, 2U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(manager.texture_residency_requests[0].mips == 2U);
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request_with_priority(
        &manager, &fallback_texture, 2U, 7U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(manager.texture_residency_requests[0].priority == 7U);
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request(
        &manager, &fallback_texture, 1U) == HENKA_SUCCESS);
    {
        henka_texture_residency_diagnostics residency;
        HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
            &manager, &residency) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(residency.queued_request_count == 1U);
        HENKA_TEST_ASSERT(henka_assets_process_texture_residency_requests(
            &manager, 1U, &processed_residency_requests) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(processed_residency_requests == 1U);
        HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
            &manager, &residency) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(residency.queued_request_count == 0U);
        HENKA_TEST_ASSERT(residency.failed_request_count == 1U);
        HENKA_TEST_ASSERT(residency.unknown_failed_request_count == 1U);
    }
    texture_entries[1].metadata.fallback = false;
    texture_entries[1].owns_texture = true;
    priority_texture.content_revision = 4U;
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request_with_priority(
        &manager, &priority_texture, 2U, 9U) == HENKA_SUCCESS);
    priority_texture.content_revision = 5U;
    HENKA_TEST_ASSERT(henka_assets_process_texture_residency_requests(
        &manager, 1U, &processed_residency_requests) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(processed_residency_requests == 1U);
    {
        henka_texture_residency_diagnostics residency;
        HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
            &manager, &residency) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(residency.failed_request_count == 1U);
        HENKA_TEST_ASSERT(residency.cancelled_request_count == 1U);
    }
    priority_texture.content_revision = 0U;
    texture_entries[1].resident_gpu_bytes = 1U;
    manager.texture_resident_bytes = 2U;
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request_with_priority(
        &manager, &fallback_texture, 2U, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request_with_priority(
        &manager, &priority_texture, 1U, 8U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_process_texture_residency_requests(
        &manager, 1U, &processed_residency_requests) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(processed_residency_requests == 1U);
    HENKA_TEST_ASSERT(manager.texture_residency_request_count == 1U);
    HENKA_TEST_ASSERT(manager.texture_residency_requests[0].texture == &fallback_texture);
    HENKA_TEST_ASSERT(henka_assets_process_texture_residency_requests(
        &manager, 1U, &processed_residency_requests) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(processed_residency_requests == 1U);
    HENKA_TEST_ASSERT(manager.texture_residency_request_count == 0U);
    {
        henka_texture_residency_diagnostics residency;
        HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
            &manager, &residency) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(residency.failed_request_count == 3U);
        HENKA_TEST_ASSERT(residency.unknown_failed_request_count == 3U);
        HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request(
            &manager, &fallback_texture, 2U) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_assets_cancel_texture_residency_requests(
            &manager, &cancelled_residency_requests) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(cancelled_residency_requests == 1U);
        HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
            &manager, &residency) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(residency.queued_request_count == 0U);
        HENKA_TEST_ASSERT(residency.cancelled_request_count == 2U);
    }
    manager.texture_count = stress_request_count;
    memset(stress_textures, 0, sizeof(stress_textures));
    for (size_t stress_index = 2U; stress_index < stress_request_count; ++stress_index)
    {
        texture_entries[stress_index].texture = &stress_textures[stress_index];
        texture_entries[stress_index].owns_texture = true;
        texture_entries[stress_index].metadata.fallback = false;
    }
    for (size_t stress_index = 0U; stress_index < stress_request_count - 1U; ++stress_index)
    {
        HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request_with_priority(
            &manager, texture_entries[stress_index].texture, 2U,
            (uint32_t)stress_index) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(manager.texture_residency_request_count == stress_request_count - 1U);
    HENKA_TEST_ASSERT(manager.texture_residency_request_capacity == stress_request_count - 1U);
    henka_memory_test_fail_after(0U);
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request_with_priority(
        &manager, texture_entries[stress_request_count - 1U].texture, 1U, 0U) == HENKA_ERROR_OUT_OF_MEMORY);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(manager.texture_residency_request_count == stress_request_count - 1U);
    HENKA_TEST_ASSERT(manager.texture_residency_requests[0].texture == texture_entries[0].texture);
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request_with_priority(
        &manager, texture_entries[stress_request_count - 1U].texture, 1U, 0U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(manager.texture_residency_request_count == stress_request_count);
    HENKA_TEST_ASSERT(manager.texture_residency_requests[0].texture == texture_entries[0].texture);
    HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request_with_priority(
        &manager, texture_entries[stress_request_count - 1U].texture, 3U, UINT32_MAX) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(manager.texture_residency_requests[stress_request_count - 1U].priority == UINT32_MAX);
    HENKA_TEST_ASSERT(manager.texture_residency_request_count == stress_request_count);
    /* Invalidate the highest-priority request to exercise actual queue order
     * without requiring GPU work on this deliberately CPU-only fixture. */
    ++stress_textures[stress_request_count - 1U].content_revision;
    HENKA_TEST_ASSERT(henka_assets_process_texture_residency_requests(
        &manager, 1U, &processed_residency_requests) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(processed_residency_requests == 1U);
    HENKA_TEST_ASSERT(manager.texture_residency_request_count == stress_request_count - 1U);
    HENKA_TEST_ASSERT(manager.texture_residency_requests[0].texture == texture_entries[0].texture);
    HENKA_TEST_ASSERT(henka_assets_cancel_texture_residency_requests(
        &manager, &cancelled_residency_requests) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(cancelled_residency_requests == stress_request_count - 1U);
    HENKA_TEST_ASSERT(manager.texture_residency_requests == NULL &&
        manager.texture_residency_request_capacity == 0U);
    /* Use stale revisions to test measured service without native GPU work. */
    for (size_t stress_index = 2U; stress_index < stress_request_count; ++stress_index)
    {
        HENKA_TEST_ASSERT(henka_assets_queue_texture_residency_request_with_priority(
            &manager, texture_entries[stress_index].texture, 2U,
            (uint32_t)stress_index) == HENKA_SUCCESS);
        ++stress_textures[stress_index].content_revision;
    }
    HENKA_TEST_ASSERT(henka_assets_service_texture_residency(
        &manager, 0.0, &processed_residency_requests, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(processed_residency_requests == 0U);
    HENKA_TEST_ASSERT(manager.texture_residency_request_count == stress_request_count - 2U);
    HENKA_TEST_ASSERT(henka_assets_service_texture_residency(
        &manager, DBL_MIN, &processed_residency_requests, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(processed_residency_requests == 1U);
    HENKA_TEST_ASSERT(manager.texture_residency_request_count == stress_request_count - 3U);
    while (manager.texture_residency_request_count != 0U)
    {
        const size_t before = manager.texture_residency_request_count;
        HENKA_TEST_ASSERT(henka_assets_service_texture_residency(
            &manager, 1000.0, &processed_residency_requests, NULL) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(processed_residency_requests > 0U);
        HENKA_TEST_ASSERT(before - manager.texture_residency_request_count ==
            processed_residency_requests);
    }
    HENKA_TEST_ASSERT(henka_assets_cancel_texture_residency_requests(
        &manager, &cancelled_residency_requests) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(cancelled_residency_requests == 0U);
    manager.texture_count = 2U;
    texture_entries[0].metadata.fallback = true;
    texture_entries[0].owns_texture = false;
    texture_entries[0].resident_gpu_bytes = 0U;
    manager.texture_resident_bytes = 0U;
    memset(&material_entry, 0, sizeof(material_entry));
    material_entry.key = "assets/models/reload.gltf";
    material_entry.source_path = "assets/models/reload.gltf";
    material_entry.material = henka_material_default();
    material_entry.material.shader = &managed_shader;
    material_entry.material.use_texture = true;
    material_entry.material.base_color_texture = &fallback_texture;
    transmission_texture = (henka_texture){0};
    transmission_texture.descriptor = henka_texture_descriptor_default_data();
    transmission_texture.backend_data = (void*)1;
    material_entry.material.transmission_texture = &transmission_texture;
    thickness_texture = (henka_texture){0};
    thickness_texture.descriptor = henka_texture_descriptor_default_data();
    thickness_texture.backend_data = (void*)2;
    material_entry.material.thickness_texture = &thickness_texture;
    fallback_texture.descriptor = henka_texture_descriptor_default_color();
    material_entry.source_kind = HENKA_MATERIAL_ASSET_SOURCE_GLTF;
    material_entry.revision = 4U;
    material_entry_array[0] = &material_entry;
    manager.material_entries = material_entry_array;
    manager.material_count = 1U;
    manager.material_capacity = 1U;
    memset(&alternate_shader, 0, sizeof(alternate_shader));
    material_asset = (henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_material_asset(
        &manager,
        "assets/models/reload.gltf",
        &alternate_shader,
        &material_asset) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(material_asset == (henka_material_asset*)1);
    material_asset = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_material_asset(
        &manager,
        "assets/models/reload.gltf",
        &managed_shader,
        &material_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_asset == &material_entry);
    material_asset = (henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_material_asset(
        &manager,
        "assets/models/reload.gltf",
        &material_asset) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_asset == NULL);
    material_entry.revision = UINT64_MAX;
    material_asset = (henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_material_asset(
        &manager,
        "assets/models/reload.gltf",
        &material_asset) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(material_asset == NULL);
    HENKA_TEST_ASSERT(material_entry.revision == UINT64_MAX);
    material_entry.revision = 4U;
    material_asset = (henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_reload_material_asset(
        &manager,
        &material_entry,
        &material_asset) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_asset == NULL);
    HENKA_TEST_ASSERT(manager.material_entries[0] == &material_entry);
    HENKA_TEST_ASSERT(material_entry.material.shader == &managed_shader);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_revision(
        &material_entry, &material_revision) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_revision == 4U);
    HENKA_TEST_ASSERT(henka_assets_get_material_asset_dependencies(
        &material_entry, &material_dependencies) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_dependencies.definition_revision == 4U);
    HENKA_TEST_ASSERT(material_dependencies.dependency_count == 3U);
    HENKA_TEST_ASSERT(material_dependencies.dependencies[0].slot ==
        HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR);
    HENKA_TEST_ASSERT(material_dependencies.dependencies[1].slot ==
        HENKA_MATERIAL_TEXTURE_SLOT_TRANSMISSION);
    HENKA_TEST_ASSERT(material_dependencies.dependencies[2].slot ==
        HENKA_MATERIAL_TEXTURE_SLOT_THICKNESS);
    {
        henka_material_asset terrain_asset = {0};
        henka_material_dependency_info terrain_dependencies;
        terrain_asset.material = henka_material_terrain_default();
        terrain_asset.material.terrain_layers[0].base_color_texture = &fallback_texture;
        terrain_asset.material.terrain_layers[1].normal_texture = &fallback_texture;
        terrain_asset.material.terrain_layers[2].metallic_roughness_texture = &fallback_texture;
        terrain_asset.revision = 9U;
        HENKA_TEST_ASSERT(henka_assets_get_material_asset_dependencies(
            &terrain_asset, &terrain_dependencies) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(terrain_dependencies.definition_revision == 9U);
        HENKA_TEST_ASSERT(terrain_dependencies.dependency_count == 3U);
        HENKA_TEST_ASSERT(terrain_dependencies.dependencies[0].slot ==
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_BASE_COLOR);
        HENKA_TEST_ASSERT(terrain_dependencies.dependencies[1].slot ==
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_NORMAL);
        HENKA_TEST_ASSERT(terrain_dependencies.dependencies[2].slot ==
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_METALLIC_ROUGHNESS);
    }
    {
        henka_material_asset complete_asset = {0};
        henka_material_dependency_info complete_dependencies;
        size_t layer_index;

        complete_asset.material = henka_material_terrain_default();
        complete_asset.material.base_color_texture = &fallback_texture;
        complete_asset.material.normal_texture = &fallback_texture;
        complete_asset.material.metallic_roughness_texture = &fallback_texture;
        complete_asset.material.occlusion_texture = &fallback_texture;
        complete_asset.material.emissive_texture = &fallback_texture;
        complete_asset.material.transmission_texture = &fallback_texture;
        complete_asset.material.thickness_texture = &fallback_texture;
        for (layer_index = 0U; layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer_index)
        {
            complete_asset.material.terrain_layers[layer_index].base_color_texture = &fallback_texture;
            complete_asset.material.terrain_layers[layer_index].normal_texture = &fallback_texture;
            complete_asset.material.terrain_layers[layer_index].metallic_roughness_texture = &fallback_texture;
        }
        complete_asset.revision = 12U;
        HENKA_TEST_ASSERT(henka_assets_get_material_asset_dependencies(
            &complete_asset, &complete_dependencies) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(complete_dependencies.dependency_count == 19U);
    }
    {
        henka_material runtime_material = henka_material_terrain_default();
        henka_material invalid_runtime_material;
        henka_material_asset* runtime_asset = NULL;
        henka_material_asset* collision_asset = NULL;
        henka_material_dependency_info runtime_dependencies;
        henka_shader foreign_shader;
        const size_t allocation_count_before = henka_memory_get_allocation_count();

        memset(&runtime_material_manager, 0, sizeof(runtime_material_manager));
        memset(&runtime_material_entries, 0, sizeof(runtime_material_entries));
        memset(&runtime_material_shader_entries, 0, sizeof(runtime_material_shader_entries));
        memset(&runtime_material_texture_entries, 0, sizeof(runtime_material_texture_entries));
        runtime_material_manager.material_entries = runtime_material_entries;
        runtime_material_manager.material_capacity = 1U;
        runtime_material_shader_entries[0].shader = &managed_shader;
        runtime_material_manager.shader_entries = runtime_material_shader_entries;
        runtime_material_manager.shader_count = 1U;
        runtime_material_manager.shader_capacity = 1U;
        runtime_material_texture_entries[0].texture = &fallback_texture;
        runtime_material_manager.texture_entries = runtime_material_texture_entries;
        runtime_material_manager.texture_count = 1U;
        runtime_material_manager.texture_capacity = 1U;
        runtime_material.shader = &managed_shader;
        runtime_material.name = "Runtime Terrain Material";
        runtime_material.terrain_layers[0].base_color_texture = &fallback_texture;
        HENKA_TEST_ASSERT(henka_assets_adopt_runtime_material(
            &runtime_material_manager,
            "runtime/terrain/reference",
            &runtime_material,
            &runtime_asset) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(runtime_asset != NULL);
        HENKA_TEST_ASSERT(henka_assets_get_material_asset_revision(
            runtime_asset, &material_revision) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(material_revision == 1U);
        HENKA_TEST_ASSERT(henka_assets_get_material_asset_dependencies(
            runtime_asset, &runtime_dependencies) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(runtime_dependencies.dependency_count == 1U);
        HENKA_TEST_ASSERT(runtime_dependencies.dependencies[0].slot ==
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_BASE_COLOR);
        memset(&foreign_shader, 0, sizeof(foreign_shader));
        invalid_runtime_material = runtime_material;
        invalid_runtime_material.shader = &foreign_shader;
        runtime_asset = (henka_material_asset*)1;
        HENKA_TEST_ASSERT(henka_assets_adopt_runtime_material(
            &runtime_material_manager,
            "runtime/terrain/foreign-dependency",
            &invalid_runtime_material,
            &runtime_asset) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(runtime_asset == (henka_material_asset*)1);
        HENKA_TEST_ASSERT(henka_assets_adopt_runtime_material(
            &runtime_material_manager,
            "runtime/terrain/reference",
            &runtime_material,
            &collision_asset) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(collision_asset == NULL);
        henka_free(runtime_material_entries[0]->key);
        henka_free(runtime_material_entries[0]->source_path);
        henka_free(runtime_material_entries[0]->display_name);
        henka_free(runtime_material_entries[0]->owned_runtime_name);
        henka_free(runtime_material_entries[0]);
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocation_count_before);
    }
    HENKA_TEST_ASSERT(henka_assets_create_material_instance(
        &material_entry, &material_instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_float(
        &material_instance, HENKA_MATERIAL_INSTANCE_METALLIC, 0.8f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_float(
        &material_instance, HENKA_MATERIAL_INSTANCE_TRANSMISSION, 0.65f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_float(
        &material_instance, HENKA_MATERIAL_INSTANCE_SUBSURFACE, 0.55f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_float(
        &material_instance, HENKA_MATERIAL_INSTANCE_THICKNESS, 0.35f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_float(
        &material_instance, HENKA_MATERIAL_INSTANCE_ATTENUATION_DISTANCE, 3.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_vec3(
        &material_instance, HENKA_MATERIAL_INSTANCE_ATTENUATION_COLOR,
        (henka_vec3){0.5f, 0.6f, 0.7f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_vec3(
        &material_instance, HENKA_MATERIAL_INSTANCE_SUBSURFACE_COLOR,
        (henka_vec3){0.9f, 0.4f, 0.25f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_bool(
        &material_instance, HENKA_MATERIAL_INSTANCE_DOUBLE_SIDED, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_alpha_mode(
        &material_instance, HENKA_MATERIAL_ALPHA_MASKED) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_texture(
        &material_instance, HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!material_instance.material.use_texture);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_texture(
        &material_instance, HENKA_MATERIAL_TEXTURE_SLOT_TRANSMISSION, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_texture(
        &material_instance, HENKA_MATERIAL_TEXTURE_SLOT_THICKNESS, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_instance.texture_override_mask == 3U);
    HENKA_TEST_ASSERT(henka_assets_get_material_instance_dependencies(
        &material_instance, &material_dependencies) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_dependencies.definition_revision == 4U);
    HENKA_TEST_ASSERT(material_dependencies.dependency_count == 0U);
    material_entry.material.roughness = 0.8f;
    material_entry.revision = 5U;
    HENKA_TEST_ASSERT(henka_assets_refresh_material_instance(&material_instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_instance.definition_revision == 5U);
    HENKA_TEST_ASSERT(material_instance.material.metallic == 0.8f);
    HENKA_TEST_ASSERT(material_instance.material.transmission == 0.65f);
    HENKA_TEST_ASSERT(material_instance.material.transmission_texture == NULL);
    HENKA_TEST_ASSERT(material_instance.material.subsurface == 0.55f);
    HENKA_TEST_ASSERT(material_instance.material.thickness == 0.35f);
    HENKA_TEST_ASSERT(material_instance.material.attenuation_distance == 3.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(material_instance.material.attenuation_color.z, 0.7f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(material_instance.material.subsurface_color.y, 0.4f, 0.0001f);
    HENKA_TEST_ASSERT(material_instance.material.roughness == 0.8f);
    HENKA_TEST_ASSERT(material_instance.material.double_sided);
    HENKA_TEST_ASSERT(material_instance.material.alpha_mode == HENKA_MATERIAL_ALPHA_MASKED);
    HENKA_TEST_ASSERT(!material_instance.material.use_texture);
    HENKA_TEST_ASSERT(henka_assets_material_instance_reset_override(
        &material_instance, HENKA_MATERIAL_INSTANCE_METALLIC) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_instance.material.metallic == material_entry.material.metallic);
    HENKA_TEST_ASSERT(henka_assets_material_instance_reset_override(
        &material_instance, HENKA_MATERIAL_INSTANCE_TRANSMISSION_TEXTURE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_instance.material.transmission_texture ==
        material_entry.material.transmission_texture);
    HENKA_TEST_ASSERT(henka_assets_material_instance_reset_override(
        &material_instance, HENKA_MATERIAL_INSTANCE_THICKNESS_TEXTURE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_instance.material.thickness_texture ==
        material_entry.material.thickness_texture);
    HENKA_TEST_ASSERT(henka_assets_material_instance_reset_overrides(
        &material_instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(material_instance.override_mask == 0U);
    HENKA_TEST_ASSERT(material_instance.material.alpha_mode == material_entry.material.alpha_mode);
    HENKA_TEST_ASSERT(material_instance.material.use_texture);
    HENKA_TEST_ASSERT(material_instance.material.base_color_texture ==
        material_entry.material.base_color_texture);
    material_scene = NULL;
    material_entity = HENKA_INVALID_ENTITY;
    material_entity_peer = HENKA_INVALID_ENTITY;
    HENKA_TEST_ASSERT(henka_scene_create(&material_scene) == HENKA_SUCCESS);
    material_entity = henka_scene_create_entity_named(material_scene, "Material Instance Target");
    material_entity_peer = henka_scene_create_entity_named(material_scene, "Material Instance Peer");
    HENKA_TEST_ASSERT(material_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(material_entity_peer != HENKA_INVALID_ENTITY);
    material_scene_revision_before = henka_scene_get_render_revision(material_scene);
    HENKA_TEST_ASSERT(henka_assets_apply_material_instance_to_entity(
        &material_instance, material_scene, material_entity) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(material_scene) ==
        material_scene_revision_before + 1U);
    HENKA_TEST_ASSERT(henka_scene_get_material_asset_state(
        material_scene,
        material_entity,
        &applied_material_asset_revision,
        &applied_material_overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(applied_material_asset_revision == 0U);
    HENKA_TEST_ASSERT(applied_material_overridden);
    HENKA_TEST_ASSERT(henka_assets_apply_material_instance_to_entity(
        &material_instance, material_scene, material_entity_peer) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        material_scene, material_entity, &applied_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        material_scene, material_entity_peer, &peer_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(applied_material.roughness == material_entry.material.roughness);
    peer_roughness_before = peer_material.roughness;

    HENKA_TEST_ASSERT(henka_assets_material_instance_set_float(
        &material_instance, HENKA_MATERIAL_INSTANCE_ROUGHNESS, 0.33f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_apply_material_instance_to_entity(
        &material_instance, material_scene, material_entity) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        material_scene, material_entity, &applied_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        material_scene, material_entity_peer, &peer_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(applied_material.roughness, 0.33f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(peer_material.roughness, peer_roughness_before, 0.0001f);

    HENKA_TEST_ASSERT(henka_assets_material_instance_reset_override(
        &material_instance, HENKA_MATERIAL_INSTANCE_ROUGHNESS) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_apply_material_instance_to_entity(
        &material_instance, material_scene, material_entity) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        material_scene, material_entity, &applied_material) == HENKA_SUCCESS);
    {
        const henka_material_asset* applied_asset = NULL;
        HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset(
            material_scene, material_entity, &applied_asset) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(applied_asset == &material_entry);
    }
    HENKA_TEST_ASSERT(applied_material.roughness == material_entry.material.roughness);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_float(
        &material_instance, HENKA_MATERIAL_INSTANCE_IOR, 0.5f) ==
        HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_assets_get_material_instance_material(
        &material_instance, &applied_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(applied_material.ior, material_entry.material.ior, 0.0001f);
    material_scene_revision_before = henka_scene_get_render_revision(material_scene);
    henka_memory_test_fail_after(0U);
    HENKA_TEST_ASSERT(henka_assets_apply_material_instance_to_entity(
        &material_instance, material_scene, material_entity) == HENKA_ERROR_OUT_OF_MEMORY);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(material_scene) ==
        material_scene_revision_before);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        material_scene, material_entity, &applied_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(applied_material.roughness == material_entry.material.roughness);

    /* A direct glTF/material-definition binding refreshes after reimport,
     * while an explicitly applied instance remains authoritative. */
    refresh_scene = NULL;
    refresh_entity = HENKA_INVALID_ENTITY;
    HENKA_TEST_ASSERT(henka_scene_create(&refresh_scene) == HENKA_SUCCESS);
    refresh_entity = henka_scene_create_entity_named(refresh_scene, "Definition Refresh Target");
    HENKA_TEST_ASSERT(refresh_entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_apply_material_asset(
        refresh_scene,
        refresh_entity,
        &material_entry,
        material_entry.material,
        material_entry.revision) == HENKA_SUCCESS);
    material_entry.material.roughness = 0.17f;
    material_entry.revision += 1U;
    refreshed_material_count = 0U;
    HENKA_TEST_ASSERT(henka_assets_refresh_scene_material_bindings(
        &manager, refresh_scene, &refreshed_material_count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(refreshed_material_count == 1U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        refresh_scene, refresh_entity, &applied_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(applied_material.roughness, 0.17f, 0.0001f);
    HENKA_TEST_ASSERT(henka_assets_create_material_instance(
        &material_entry, &material_instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_material_instance_set_float(
        &material_instance, HENKA_MATERIAL_INSTANCE_ROUGHNESS, 0.91f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_apply_material_instance_to_entity(
        &material_instance, refresh_scene, refresh_entity) == HENKA_SUCCESS);
    material_entry.material.roughness = 0.29f;
    material_entry.revision += 1U;
    refreshed_material_count = 0U;
    HENKA_TEST_ASSERT(henka_assets_refresh_scene_material_bindings(
        &manager, refresh_scene, &refreshed_material_count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(refreshed_material_count == 0U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        refresh_scene, refresh_entity, &applied_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(applied_material.roughness, 0.91f, 0.0001f);
    henka_scene_destroy(refresh_scene);
    refresh_scene = NULL;
    henka_scene_destroy(material_scene);
    material_scene = NULL;
    HENKA_TEST_ASSERT(henka_assets_apply_material_instance_to_entity(
        NULL, NULL, HENKA_INVALID_ENTITY) == HENKA_ERROR_INVALID_ARGUMENT);
    scene_entry = henka_calloc(1U, sizeof(*scene_entry));
    HENKA_TEST_ASSERT(scene_entry != NULL);
    scene_entry->key = "assets/models/reload-scene.gltf";
    scene_entry->source_path = "assets/models/reload-scene.gltf";
    scene_entry->shader = &managed_shader;
    scene_entry->data.scene_count = 2U;
    scene_entry->data.active_scene_index = 0U;
    henka_material_asset entry_wrapper = {0};
    henka_material_asset* entry_wrappers[1] = {&entry_wrapper};
    bool entry_ready[1] = {false};
    scene_entry->material_assets = entry_wrappers;
    scene_entry->material_ready = entry_ready;
    scene_entry->material_slot_count = 1U;
    scene_entry->data.material_count = 1U;
    scene_entry->metadata.type = HENKA_ASSET_TYPE_GLTF_SCENE;
    scene_entry_array[0] = scene_entry;
    manager.gltf_scene_entries = scene_entry_array;
    manager.gltf_scene_count = 1U;
    manager.gltf_scene_capacity = 1U;
    scene_asset = (henka_gltf_scene_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_scene_asset(
        &manager,
        "assets/models/reload-scene.gltf",
        &alternate_shader,
        &scene_asset) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(scene_asset == (henka_gltf_scene_asset*)1);
    scene_asset = NULL;
    HENKA_TEST_ASSERT(henka_assets_load_gltf_scene_asset(
        &manager,
        "assets/models/reload-scene.gltf",
        &managed_shader,
        &scene_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_asset == scene_entry);
    scene_entry->revision = UINT64_MAX;
    scene_asset = (henka_gltf_scene_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_scene_asset(
        &manager,
        "assets/models/reload-scene.gltf",
        &scene_asset) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(scene_asset == NULL);
    HENKA_TEST_ASSERT(scene_entry->revision == UINT64_MAX);
    scene_entry->revision = 1U;
    scene_entry->material_ready[0] = true;
    scene_entry->material_assets[0]->revision = UINT64_MAX;
    material_asset = (henka_material_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_reload_material_asset(
        &manager,
        scene_entry->material_assets[0],
        &material_asset) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(material_asset == NULL);
    HENKA_TEST_ASSERT(scene_entry->material_assets[0]->revision == UINT64_MAX);
    scene_entry->material_ready[0] = false;
    scene_entry->material_assets[0]->revision = 0U;
    HENKA_TEST_ASSERT(manager.gltf_scene_entries[0] == scene_entry);
    scene_asset = (henka_gltf_scene_asset*)1;
    HENKA_TEST_ASSERT(henka_assets_reload_gltf_scene_asset(
        &manager,
        "assets/models/reload-scene.gltf",
        &scene_asset) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_asset == NULL);
    HENKA_TEST_ASSERT(manager.gltf_scene_entries[0] == scene_entry);
    HENKA_TEST_ASSERT(scene_entry->data.primitive_count == 0U);
    HENKA_TEST_ASSERT(henka_assets_set_gltf_scene_active_scene(scene_entry, 2U) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_entry->data.active_scene_index == 0U);
    HENKA_TEST_ASSERT(henka_assets_set_gltf_scene_active_scene(scene_entry, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene_entry->data.active_scene_index == 1U);
    texture = (henka_texture*)1;
    HENKA_TEST_ASSERT(henka_assets_retry_failed_texture(
        &manager,
        "assets/textures/a.png",
        &texture) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(texture == NULL);
    HENKA_TEST_ASSERT(texture_entries[0].texture ==
        &fallback_texture);
    HENKA_TEST_ASSERT(texture_entries[0].metadata.fallback);

    memset(&metadata, 0x5a, sizeof(metadata));
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata(
        &manager,
        &fallback_mesh,
        &metadata) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(metadata.source_path == NULL);
#if defined(_WIN32)
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata_for_path(
        &manager,
        "ASSETS\\models\\.\\A.OBJ",
        &metadata) == HENKA_SUCCESS);
#else
    HENKA_TEST_ASSERT(henka_assets_get_mesh_metadata_for_path(
        &manager,
        "assets\\models\\.\\a.obj",
        &metadata) == HENKA_SUCCESS);
#endif
    HENKA_TEST_ASSERT(strcmp(
        metadata.source_path,
        "Assets/Models/A.obj") == 0);

    memset(&metadata, 0x5a, sizeof(metadata));
    HENKA_TEST_ASSERT(henka_assets_get_texture_metadata_for_path(
        &manager,
        "/assets/textures/b.png",
        &metadata) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(metadata.source_path == NULL);
    HENKA_TEST_ASSERT(manager.texture_count == 2U);

    memset(&managed_shader, 0, sizeof(managed_shader));
    managed_shader.asset_manager_owned = true;
    henka_shader_destroy(&managed_shader);
    HENKA_TEST_ASSERT(managed_shader.asset_manager_owned);
    fallback_texture.asset_manager_owned = true;
    henka_texture_destroy(&fallback_texture);
    HENKA_TEST_ASSERT(fallback_texture.asset_manager_owned);
    fallback_mesh.asset_manager_owned = true;
    henka_mesh_destroy(&fallback_mesh);
    HENKA_TEST_ASSERT(fallback_mesh.asset_manager_owned);

    resolved_path = NULL;
    HENKA_TEST_ASSERT(henka_assets_resolve_path(NULL, NULL, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_assets_resolve_path("C:/HenkaSandbox3D", NULL, &resolved_path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_assets_resolve_path("C:/HenkaSandbox3D", "assets/shaders/basic_lit.vert", NULL) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT(henka_assets_resolve_path(
        "C:/HenkaSandbox3D",
        "assets/shaders/basic_lit.vert",
        &resolved_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(resolved_path, "C:/HenkaSandbox3D/assets/shaders/basic_lit.vert") == 0);
    henka_free(resolved_path);

    HENKA_TEST_ASSERT(henka_assets_resolve_path(
        "C:/HenkaSandbox3D/",
        "assets\\textures\\cube_albedo.png",
        &resolved_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(resolved_path, "C:/HenkaSandbox3D/assets/textures/cube_albedo.png") == 0);
    henka_free(resolved_path);

    HENKA_TEST_ASSERT(henka_assets_resolve_path(
        "",
        "assets/models/henka_marker.obj",
        &resolved_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(resolved_path, "assets/models/henka_marker.obj") == 0);
    henka_free(resolved_path);

    resolved_path = NULL;
    HENKA_TEST_ASSERT(henka_assets_resolve_path("C:/HenkaSandbox3D", "../outside.obj", &resolved_path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(resolved_path == NULL);
    HENKA_TEST_ASSERT(henka_assets_resolve_path("C:/HenkaSandbox3D", "assets/../outside.obj", &resolved_path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(resolved_path == NULL);
    HENKA_TEST_ASSERT(henka_assets_resolve_path("C:/HenkaSandbox3D", "D:/Shared/henka_marker.obj", &resolved_path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(resolved_path == NULL);
    HENKA_TEST_ASSERT(henka_assets_resolve_path("C:/HenkaSandbox3D", "\\\\server\\share\\henka_marker.obj", &resolved_path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(resolved_path == NULL);
    HENKA_TEST_ASSERT(henka_assets_resolve_path("C:/HenkaSandbox3D", "assets/CON/model.obj", &resolved_path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(resolved_path == NULL);
    henka_free(scene_entry);
}

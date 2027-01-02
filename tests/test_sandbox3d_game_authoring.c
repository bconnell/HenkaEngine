#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <errno.h>

#if defined(_WIN32)
#include <direct.h>
#include <process.h>
#define sandbox3d_test_make_directory(path) _mkdir(path)
#define sandbox3d_test_remove_directory(path) _rmdir(path)
#define sandbox3d_test_get_current_directory(path, size) _getcwd(path, (int)(size))
#define sandbox3d_test_change_directory(path) _chdir(path)
#define sandbox3d_test_process_id() _getpid()
#else
#include <sys/stat.h>
#include <unistd.h>
#define sandbox3d_test_make_directory(path) mkdir(path, 0777)
#define sandbox3d_test_remove_directory(path) rmdir(path)
#define sandbox3d_test_get_current_directory(path, size) getcwd(path, size)
#define sandbox3d_test_change_directory(path) chdir(path)
#define sandbox3d_test_process_id() getpid()
#endif

#include <henka/audio.h>
#include <henka/assets.h>
#include <henka/camera.h>
#include <henka/core.h>
#include <henka/engine.h>
#include <henka/physics.h>
#include <henka/persistence.h>
#include <henka/prefab.h>
#include <henka/scene.h>

#include "../examples/sandbox3d/game_authoring.h"
#include "../examples/sandbox3d/document_transition.h"
#include "../examples/sandbox3d/script_editor_model.h"
#include "../examples/sandbox3d/scene_name_editor.h"
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/scene/scene_internal.h"

static bool sandbox3d_test_files_equal(const char* left_path, const char* right_path)
{
    FILE* left = NULL;
    FILE* right = NULL;
    unsigned char left_bytes[4096];
    unsigned char right_bytes[4096];
    bool equal = true;

    if (left_path == NULL || right_path == NULL)
    {
        return false;
    }
#if defined(_WIN32)
    if (fopen_s(&left, left_path, "rb") != 0 ||
        fopen_s(&right, right_path, "rb") != 0)
    {
        equal = false;
    }
#else
    left = fopen(left_path, "rb");
    right = fopen(right_path, "rb");
#endif
    if (left == NULL || right == NULL)
    {
        equal = false;
    }
    while (equal)
    {
        size_t left_count = fread(left_bytes, 1U, sizeof(left_bytes), left);
        size_t right_count = fread(right_bytes, 1U, sizeof(right_bytes), right);
        if (left_count != right_count ||
            memcmp(left_bytes, right_bytes, left_count) != 0)
        {
            equal = false;
            break;
        }
        if (left_count == 0U)
        {
            equal = !ferror(left) && !ferror(right);
            break;
        }
    }
    if (left != NULL && fclose(left) != 0)
    {
        equal = false;
    }
    if (right != NULL && fclose(right) != 0)
    {
        equal = false;
    }
    return equal;
}

static bool test_create_prefab_asset_from_authored_scene(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "prefab_create_from_authoring.hprefab";
    const char* file_path = "build/test_tmp/prefab_create_from_authoring.hprefab";
    henka_scene* scene = NULL;
    henka_scene* target_scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_prefab* loaded_prefab = NULL;
    henka_entity root = HENKA_INVALID_ENTITY;
    henka_entity instance_root = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_object_info info;
    bool success = false;

    (void)remove(file_path);
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        (root = henka_scene_create_entity_named(scene, "Authoring Prefab Root")) ==
            HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(scene, "authoring_prefab_scene.hscene", &authoring) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, root, &document_id) != HENKA_SUCCESS ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_create_prefab_asset(
            authoring, root, project_root, relative_path) != HENKA_SUCCESS ||
        henka_prefab_load_file(
            NULL, NULL, project_root, relative_path, &loaded_prefab) != HENKA_SUCCESS ||
        loaded_prefab == NULL ||
        henka_prefab_get_entity_count(loaded_prefab) != 1U ||
        henka_scene_create(&target_scene) != HENKA_SUCCESS ||
        henka_prefab_instantiate(
            loaded_prefab,
            target_scene,
            henka_transform_identity(),
            &instance_root) != HENKA_SUCCESS ||
        henka_scene_get_entity_info(target_scene, instance_root, &info) != HENKA_SUCCESS ||
        strcmp(info.name, "Authoring Prefab Root") != 0)
    {
        goto cleanup;
    }

    henka_scene_destroy_entity(scene, root);
    root = HENKA_INVALID_ENTITY;
    if (sandbox3d_game_authoring_create_prefab_asset(
            authoring, root, project_root, relative_path) != HENKA_ERROR_INVALID_ARGUMENT)
    {
        goto cleanup;
    }
    henka_prefab_destroy(loaded_prefab);
    loaded_prefab = NULL;
    if (henka_prefab_load_file(
            NULL, NULL, project_root, relative_path, &loaded_prefab) != HENKA_SUCCESS ||
        loaded_prefab == NULL ||
        henka_prefab_get_entity_count(loaded_prefab) != 1U)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    henka_prefab_destroy(loaded_prefab);
    if (target_scene != NULL && instance_root != HENKA_INVALID_ENTITY &&
        henka_scene_is_entity_valid(target_scene, instance_root))
    {
        henka_scene_destroy_entity(target_scene, instance_root);
    }
    henka_scene_destroy(target_scene);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove(file_path);
    return success;
}

static bool test_instantiate_prefab_asset_enters_authoring_document(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "prefab_authoring_instantiate.hprefab";
    const char* file_path =
        "build/test_tmp/prefab_authoring_instantiate.hprefab";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity placed_root = HENKA_INVALID_ENTITY;
    henka_scene_document_id source_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id placed_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object placed_object;
    bool success = false;

    (void)remove(file_path);
    config.application_name = "Henka Prefab Authoring Placement Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        (source_root = henka_scene_create_entity_named(
             scene, "Prefab Placement Source")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create_with_engine(
            scene, "prefab_authoring_instantiate.hscene", engine, &authoring) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, source_root, &source_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_prefab_asset(
            authoring, source_root, project_root, relative_path) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_instantiate_prefab_asset(
            authoring,
            relative_path,
            (henka_transform){{7.0f, 0.0f, -3.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}},
            &placed_root) != HENKA_SUCCESS ||
        placed_root == HENKA_INVALID_ENTITY ||
        placed_root == source_root ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, placed_root, &placed_id, &placed_object) != HENKA_SUCCESS ||
        placed_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        placed_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        placed_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        placed_object.source.prefab_instance_root_id != placed_id ||
        placed_object.source.prefab_source_id ==
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        placed_object.source.prefab_source_revision == 0U ||
        strcmp(placed_object.source.path, relative_path) != 0 ||
        placed_object.transform.position.x != 7.0f ||
        placed_object.transform.position.z != -3.0f)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    (void)remove(file_path);
    return success;
}

static bool test_prefab_child_instances_match(
    const sandbox3d_game_authoring* authoring,
    const henka_scene* scene,
    henka_prefab_source_id source_id,
    uint64_t source_revision,
    const char* expected_name,
    float expected_x_a,
    float expected_x_b)
{
    size_t index;
    size_t matches = 0U;
    bool found_a = false;
    bool found_b = false;

    if (authoring == NULL || scene == NULL ||
        source_id == HENKA_INVALID_PREFAB_SOURCE_ID ||
        expected_name == NULL)
    {
        return false;
    }
    for (index = 0U; index < henka_scene_get_entity_count(scene); ++index)
    {
        henka_entity entity = henka_scene_get_entity_at_index(scene, index);
        henka_scene_document_id document_id =
            HENKA_INVALID_SCENE_DOCUMENT_ID;
        henka_scene_document_object object;

        if (entity == HENKA_INVALID_ENTITY ||
            sandbox3d_game_authoring_get_object_for_entity(
                authoring, entity, &document_id, &object) != HENKA_SUCCESS ||
            object.source.prefab_source_id != source_id)
        {
            continue;
        }
        ++matches;
        if (strcmp(object.name, expected_name) != 0 ||
            object.source.prefab_source_revision != source_revision)
        {
            return false;
        }
        if (fabsf(object.transform.position.x - expected_x_a) < 0.0001f)
        {
            found_a = true;
        }
        if (fabsf(object.transform.position.x - expected_x_b) < 0.0001f)
        {
            found_b = true;
        }
    }
    return matches == 2U && found_a && found_b;
}

static bool test_prefab_file_revision_matches(
    const char* project_root,
    const char* asset_path,
    uint64_t expected_revision)
{
    henka_prefab* loaded_prefab = NULL;
    bool matches = false;

    if (project_root == NULL || asset_path == NULL ||
        henka_prefab_load_file(
            NULL,
            NULL,
            project_root,
            asset_path,
            &loaded_prefab) != HENKA_SUCCESS ||
        loaded_prefab == NULL)
    {
        return false;
    }
    matches = henka_prefab_get_revision(loaded_prefab) == expected_revision;
    henka_prefab_destroy(loaded_prefab);
    return matches;
}

static bool test_prefab_update_refreshes_instances(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "prefab_authoring_update.hprefab";
    const char* file_path = "build/test_tmp/prefab_authoring_update.hprefab";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_prefab* managed_prefab = NULL;
    henka_prefab* loaded_prefab = NULL;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity source_child = HENKA_INVALID_ENTITY;
    henka_entity placed_root_a = HENKA_INVALID_ENTITY;
    henka_entity placed_root_b = HENKA_INVALID_ENTITY;
    henka_scene_document_id source_root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id source_child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object source_child_object;
    henka_bounds expected_child_bounds =
        {{-2.0f, 1.0f, 0.5f}, {3.0f, 4.0f, 5.0f}};
    henka_prefab_source_id child_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_entity source_extra = HENKA_INVALID_ENTITY;
    uint64_t previous_revision = 0U;
    size_t found_instances = 0U;
    bool found_positive_instance = false;
    bool found_negative_instance = false;
    size_t document_index;
    bool success = false;

    (void)remove(file_path);
    config.application_name = "Henka Prefab Authoring Update Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        (source_root = henka_scene_create_entity_named(
             scene, "Prefab Update Source")) == HENKA_INVALID_ENTITY ||
        (source_child = henka_scene_create_entity_named(
             scene, "Prefab Update Child")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_parent(
            scene,
            source_child,
            source_root,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_with_engine(
            scene, "prefab_authoring_update.hscene", engine, &authoring) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, source_root, &source_root_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, source_child, &source_child_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_prefab_asset(
            authoring, source_root, project_root, relative_path) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_instantiate_prefab_asset(
            authoring,
            relative_path,
            (henka_transform){{4.0f, 0.0f, 0.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}},
            &placed_root_a) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_instantiate_prefab_asset(
            authoring,
            relative_path,
            (henka_transform){{-4.0f, 0.0f, 0.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}},
            &placed_root_b) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            source_child,
            &source_child_id,
            &source_child_object) != HENKA_SUCCESS ||
        henka_scene_set_entity_name(
            scene, source_child, "Prefab Update Child Revised") !=
            HENKA_SUCCESS ||
        henka_scene_set_entity_tag(
            scene, source_child, "prefab-update-revised") != HENKA_SUCCESS ||
        henka_scene_set_entity_flags(
            scene, source_child, HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED) !=
            HENKA_SUCCESS ||
        henka_scene_set_entity_local_bounds(
            scene, source_child, expected_child_bounds) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    source_child_object.name[0] = '\0';
    (void)snprintf(
        source_child_object.name,
        sizeof(source_child_object.name),
        "%s",
        "Prefab Update Child Revised");
    source_child_object.transform.position.x = 2.5f;
    if (sandbox3d_game_authoring_update_object_for_entity(
            authoring, source_child, &source_child_object) != HENKA_SUCCESS ||
        henka_assets_load_prefab_asset(
            henka_engine_get_asset_manager(engine),
            relative_path,
            NULL,
            &managed_prefab) != HENKA_SUCCESS ||
        managed_prefab == NULL ||
        henka_prefab_get_entity_count(managed_prefab) != 2U ||
        henka_prefab_get_source_id_at(
            managed_prefab, 1U, &child_source_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    previous_revision = henka_prefab_get_revision(managed_prefab);

    /* Compatible identity is required for a source refresh. A membership
     * change must fail before the persisted manager asset or mapped instances
     * are changed. */
    source_extra = henka_scene_create_entity_named(
        scene, "Prefab Update Extra");
    if (source_extra == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_parent(
            scene,
            source_extra,
            source_root,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_update_prefab_asset_from_entity(
            authoring, project_root, relative_path, source_root) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        henka_prefab_get_revision(managed_prefab) != previous_revision ||
        !test_prefab_file_revision_matches(
            project_root, relative_path, previous_revision) ||
        !test_prefab_child_instances_match(
            authoring,
            scene,
            child_source_id,
            previous_revision,
            "Prefab Update Child",
            4.0f,
            -4.0f))
    {
        goto cleanup;
    }
    henka_scene_destroy_entity(scene, source_extra);
    source_extra = HENKA_INVALID_ENTITY;

    /* A hierarchy change is also incompatible with the persisted source
     * mapping. It must fail closed without consuming a revision or mutating
     * the instances. Restore the source hierarchy before the success path. */
    if (henka_scene_set_entity_parent(
            scene,
            source_child,
            HENKA_INVALID_ENTITY,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_update_prefab_asset_from_entity(
            authoring, project_root, relative_path, source_root) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        henka_prefab_get_revision(managed_prefab) != previous_revision ||
        !test_prefab_file_revision_matches(
            project_root, relative_path, previous_revision) ||
        !test_prefab_child_instances_match(
            authoring,
            scene,
            child_source_id,
            previous_revision,
            "Prefab Update Child",
            4.0f,
            -4.0f) ||
        henka_scene_set_entity_parent(
            scene,
            source_child,
            source_root,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            source_child,
            &source_child_id,
            &source_child_object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    source_child_object.parent_id = source_root_id;
    if (sandbox3d_game_authoring_update_object_for_entity(
            authoring, source_child, &source_child_object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    {
        const henka_result rejected_result =
            sandbox3d_game_authoring_update_prefab_asset_from_entity(
                authoring, project_root, relative_path, placed_root_a);
        const uint64_t revision_after_reject =
            henka_prefab_get_revision(managed_prefab);

        if (rejected_result != HENKA_ERROR_INVALID_ARGUMENT ||
            revision_after_reject != previous_revision ||
            sandbox3d_game_authoring_update_prefab_asset_from_entity(
                authoring, project_root, relative_path, source_root) !=
                HENKA_SUCCESS ||
            henka_prefab_get_revision(managed_prefab) !=
                previous_revision + 1U ||
            henka_prefab_load_file(
                NULL, NULL, project_root, relative_path, &loaded_prefab) !=
                HENKA_SUCCESS ||
            loaded_prefab == NULL ||
            henka_prefab_get_revision(loaded_prefab) !=
                previous_revision + 1U)
        {
            goto cleanup;
        }
    }

    for (document_index = 0U;
         document_index < henka_scene_get_entity_count(scene);
         ++document_index)
    {
        henka_scene_document_object object =
            henka_scene_document_object_default();
        henka_entity entity = HENKA_INVALID_ENTITY;
        henka_scene_object_info info = {0};
        henka_bounds instance_bounds;
        uint32_t instance_flags = HENKA_SCENE_ENTITY_FLAG_NONE;
        const char* instance_tag;

        entity = henka_scene_get_entity_at_index(scene, document_index);
        instance_tag = entity == HENKA_INVALID_ENTITY
            ? NULL
            : henka_scene_get_entity_tag(scene, entity);
        if (entity == HENKA_INVALID_ENTITY ||
            sandbox3d_game_authoring_get_object_for_entity(
                authoring, entity, &document_id, &object) != HENKA_SUCCESS ||
            object.source.prefab_source_id != child_source_id ||
            object.source.prefab_source_revision != previous_revision + 1U ||
            henka_scene_get_entity_info(scene, entity, &info) != HENKA_SUCCESS ||
            info.name == NULL ||
            strcmp(info.name, "Prefab Update Child Revised") != 0 ||
            instance_tag == NULL ||
            strcmp(instance_tag, "prefab-update-revised") != 0 ||
            henka_scene_get_entity_flags(scene, entity, &instance_flags) !=
                HENKA_SUCCESS ||
            instance_flags != HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED ||
            henka_scene_get_entity_local_bounds(
                scene, entity, &instance_bounds) != HENKA_SUCCESS ||
            instance_bounds.center.x != expected_child_bounds.center.x ||
            instance_bounds.center.y != expected_child_bounds.center.y ||
            instance_bounds.center.z != expected_child_bounds.center.z ||
            instance_bounds.extents.x != expected_child_bounds.extents.x ||
            instance_bounds.extents.y != expected_child_bounds.extents.y ||
            instance_bounds.extents.z != expected_child_bounds.extents.z)
        {
            continue;
        }
        ++found_instances;
        if (fabsf(object.transform.position.x - 6.5f) < 0.0001f)
        {
            found_positive_instance = true;
        }
        if (fabsf(object.transform.position.x + 1.5f) < 0.0001f)
        {
            found_negative_instance = true;
        }
    }
    {
        henka_transform placed_transform_a;
        henka_transform placed_transform_b;

        success = found_instances == 2U &&
        found_positive_instance &&
        found_negative_instance &&
        henka_scene_get_entity_transform(
            scene, placed_root_a, &placed_transform_a) == HENKA_SUCCESS &&
        henka_scene_get_entity_transform(
            scene, placed_root_b, &placed_transform_b) == HENKA_SUCCESS &&
        placed_transform_a.position.x == 4.0f &&
        placed_transform_b.position.x == -4.0f;
    }

cleanup:
    henka_prefab_destroy(loaded_prefab);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    (void)remove(file_path);
    (void)source_root_id;
    return success;
}

static bool test_registered_duplicate_enters_document(void)
{
    const char* relative_path = "game_authoring_duplicate.hscene";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity source = HENKA_INVALID_ENTITY;
    henka_entity duplicate = HENKA_INVALID_ENTITY;
    henka_scene_document_id source_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id duplicate_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id stale_duplicate_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object duplicate_object;
    bool success = false;

    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        (source = henka_scene_create_entity_named(
             scene, "Duplicate Source")) == HENKA_INVALID_ENTITY ||
        (duplicate = henka_scene_create_entity_named(
             scene, "Duplicate Runtime Copy")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(scene, relative_path, &authoring) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, source, &source_id) != HENKA_SUCCESS ||
        source_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_register_duplicate_entity(
            authoring, source, duplicate, &duplicate_id) != HENKA_SUCCESS ||
        duplicate_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        duplicate_id == source_id ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, duplicate, &duplicate_id, &duplicate_object) !=
            HENKA_SUCCESS ||
        strcmp(duplicate_object.name, "Duplicate Runtime Copy") != 0)
    {
        goto cleanup;
    }
    henka_scene_destroy_entity(scene, source);
    duplicate = henka_scene_create_entity_named(
        scene, "Stale Source Copy");
    if (duplicate == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_duplicate_entity(
            authoring, source, duplicate, &stale_duplicate_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        stale_duplicate_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        goto cleanup;
    }
    henka_scene_destroy_entity(scene, duplicate);
    duplicate = HENKA_INVALID_ENTITY;
    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    return success;
}

static bool test_instantiate_prefab_asset_under_parent_enters_authoring_document(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "prefab_authoring_under_parent.hprefab";
    const char* file_path =
        "build/test_tmp/prefab_authoring_under_parent.hprefab";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity source_child = HENKA_INVALID_ENTITY;
    henka_entity parent_entity = HENKA_INVALID_ENTITY;
    henka_entity placed_root = HENKA_INVALID_ENTITY;
    henka_entity placed_child = HENKA_INVALID_ENTITY;
    henka_entity invalid_placed_root = HENKA_INVALID_ENTITY;
    henka_scene_document_id source_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id placed_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id placed_child_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object placed_object;
    henka_scene_document_object placed_child_object;
    henka_entity actual_parent = HENKA_INVALID_ENTITY;
    size_t placed_child_count = 0U;
    size_t entity_count_before_invalid = 0U;
    bool success = false;

    (void)remove(file_path);
    config.application_name = "Henka Prefab Authoring Parent Placement Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        (source_root = henka_scene_create_entity_named(
             scene, "Prefab Under Parent Source")) == HENKA_INVALID_ENTITY ||
        (source_child = henka_scene_create_entity_named(
             scene, "Prefab Under Parent Child")) == HENKA_INVALID_ENTITY ||
        (parent_entity = henka_scene_create_entity_named(
             scene, "Ordinary Prefab Parent")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_parent(
            scene, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_with_engine(
            scene, "prefab_authoring_under_parent.hscene", engine, &authoring) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, source_root, &source_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, parent_entity, &parent_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_prefab_asset(
            authoring, source_root, project_root, relative_path) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_instantiate_prefab_asset_under_parent(
            authoring,
            relative_path,
            parent_entity,
            (henka_transform){{2.0f, 3.0f, 4.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}},
            &placed_root) != HENKA_SUCCESS ||
        placed_root == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, placed_root, &placed_id, &placed_object) != HENKA_SUCCESS ||
        placed_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        placed_object.parent_id != parent_id ||
        placed_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        placed_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        placed_object.source.prefab_instance_root_id != placed_id ||
        henka_scene_get_entity_parent(
            scene, placed_root, &actual_parent) != HENKA_SUCCESS ||
        actual_parent != parent_entity ||
        henka_scene_get_entity_child_count(
            scene, placed_root, &placed_child_count) != HENKA_SUCCESS ||
        placed_child_count != 1U ||
        henka_scene_get_entity_child_at_index(
            scene, placed_root, 0U, &placed_child) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            placed_child,
            &placed_child_id,
            &placed_child_object) != HENKA_SUCCESS ||
        placed_child_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        placed_child_object.parent_id != placed_id ||
        placed_child_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        placed_child_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        placed_child_object.source.prefab_instance_root_id != placed_id)
    {
        goto cleanup;
    }
    entity_count_before_invalid = henka_scene_get_entity_count(scene);
    if (sandbox3d_game_authoring_instantiate_prefab_asset_under_parent(
            authoring,
            relative_path,
            placed_root,
            henka_transform_identity(),
            &invalid_placed_root) != HENKA_ERROR_INVALID_ARGUMENT ||
        invalid_placed_root != HENKA_INVALID_ENTITY ||
        henka_scene_get_entity_count(scene) != entity_count_before_invalid)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    (void)remove(file_path);
    return success;
}

static bool test_destroy_prefab_instance_preserves_sibling(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "prefab_authoring_destroy.hprefab";
    const char* file_path = "build/test_tmp/prefab_authoring_destroy.hprefab";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* assets = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_prefab* managed_prefab = NULL;
    henka_asset_metadata prefab_metadata;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity source_child = HENKA_INVALID_ENTITY;
    henka_entity first_root = HENKA_INVALID_ENTITY;
    henka_entity first_child = HENKA_INVALID_ENTITY;
    henka_entity second_root = HENKA_INVALID_ENTITY;
    henka_entity second_child = HENKA_INVALID_ENTITY;
    henka_entity deleted_root = HENKA_INVALID_ENTITY;
    henka_scene_document_id first_root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id second_root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object second_object;
    bool success = false;

    (void)remove(file_path);
    config.application_name = "Henka Prefab Authoring Deletion Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        (source_root = henka_scene_create_entity_named(
             scene, "Prefab Delete Source Root")) == HENKA_INVALID_ENTITY ||
        (source_child = henka_scene_create_entity_named(
             scene, "Prefab Delete Source Child")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_parent(
            scene, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_with_engine(
            scene, "prefab_authoring_destroy.hscene", engine, &authoring) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, source_root, &(henka_scene_document_id){0}) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_prefab_asset(
            authoring, source_root, project_root, relative_path) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_instantiate_prefab_asset(
            authoring,
            relative_path,
            (henka_transform){{4.0f, 0.0f, 6.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}},
            &first_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_instantiate_prefab_asset(
            authoring,
            relative_path,
            (henka_transform){{-5.0f, 0.0f, 8.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}},
            &second_root) != HENKA_SUCCESS ||
        first_root == HENKA_INVALID_ENTITY ||
        second_root == HENKA_INVALID_ENTITY ||
        first_root == second_root ||
        henka_scene_get_entity_child_at_index(
            scene, first_root, 0U, &first_child) != HENKA_SUCCESS ||
        henka_scene_get_entity_child_at_index(
            scene, second_root, 0U, &second_child) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            first_root,
            &first_root_id,
            &(henka_scene_document_object){0}) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            second_root,
            &second_root_id,
            &second_object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL ||
        first_root_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        second_root_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        first_root_id == second_root_id ||
        second_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
    {
        goto cleanup;
    }
    deleted_root = first_root;
    if (sandbox3d_game_authoring_destroy_prefab_instance(
            authoring, first_child) != HENKA_SUCCESS ||
        henka_scene_is_entity_valid(scene, first_root) ||
        henka_scene_is_entity_valid(scene, first_child) ||
        !henka_scene_is_entity_valid(scene, second_root) ||
        !henka_scene_is_entity_valid(scene, second_child) ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            first_root,
            &(henka_scene_document_id){0},
            &(henka_scene_document_object){0}) == HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, first_root_id, &first_root) == HENKA_SUCCESS ||
        sandbox3d_game_authoring_destroy_prefab_instance(
            authoring, deleted_root) != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            second_root,
            &second_root_id,
            &second_object) != HENKA_SUCCESS ||
        second_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        henka_assets_load_prefab_asset(
            assets,
            relative_path,
            NULL,
            &managed_prefab) != HENKA_SUCCESS ||
        managed_prefab == NULL ||
        henka_assets_get_prefab_metadata_for_path(
            assets, relative_path, &prefab_metadata) != HENKA_SUCCESS ||
        !prefab_metadata.loaded)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    (void)remove(file_path);
    return success;
}

static bool test_persisted_prefab_materializes_through_authoring(void)
{
    const char* project_root = "build/test_tmp";
    const char* scene_path = "prefab_authoring_project.hscene";
    const char* prefab_path = "prefab_authoring_asset.hprefab";
    const char* manifest_path = "build/test_tmp/henka.project";
    const char* scene_file_path =
        "build/test_tmp/prefab_authoring_project.hscene";
    const char* prefab_file_path =
        "build/test_tmp/prefab_authoring_asset.hprefab";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* assets = NULL;
    henka_scene* prefab_source_scene = NULL;
    henka_prefab* prefab = NULL;
    henka_scene_document* document = NULL;
    henka_settings* manifest = NULL;
    henka_scene* loaded_scene = NULL;
    sandbox3d_game_authoring* loaded_authoring = NULL;
    henka_scene_document* persisted_document = NULL;
    henka_scene_document_object root_object;
    henka_scene_document_object child_object;
    henka_scene_document_object persisted_child_object;
    henka_asset_metadata prefab_metadata;
    henka_scene_document_id root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id second_root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id second_child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_prefab_source_id root_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_prefab_source_id child_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity source_child = HENKA_INVALID_ENTITY;
    henka_entity loaded_root = HENKA_INVALID_ENTITY;
    henka_entity loaded_child = HENKA_INVALID_ENTITY;
    henka_entity loaded_parent = HENKA_INVALID_ENTITY;
    henka_entity loaded_second_root = HENKA_INVALID_ENTITY;
    henka_entity loaded_second_child = HENKA_INVALID_ENTITY;
    henka_entity loaded_second_parent = HENKA_INVALID_ENTITY;
    henka_entity duplicate_prefab_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id duplicate_prefab_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_object_info root_info;
    henka_scene_object_info child_info;
    henka_transform transform;
    henka_transform authored_local_override = {
        {2.0f, 3.0f, 4.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
        {1.25f, 1.5f, 1.75f}};
    henka_transform mutated_local_override = {
        {-5.0f, -6.0f, -7.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
        {0.75f, 0.8f, 0.9f}};
    henka_result result;
    henka_result reload_result;
    henka_result document_set_result;
    henka_result document_save_result;
    bool success = false;

    config.application_name = "Henka Persisted Prefab Authoring Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    result = henka_engine_create(&config, &engine);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL ||
        henka_scene_create(&prefab_source_scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    source_root = henka_scene_create_entity_named(
        prefab_source_scene, "Prefab Source Root");
    source_child = henka_scene_create_entity_named(
        prefab_source_scene, "Prefab Source Child");
    if (source_root == HENKA_INVALID_ENTITY ||
        source_child == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_transform(
            prefab_source_scene,
            source_root,
            (henka_transform){{1.0f, 2.0f, 3.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS ||
        henka_scene_set_entity_transform(
            prefab_source_scene,
            source_child,
            (henka_transform){{4.0f, 5.0f, 6.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(
            prefab_source_scene,
            source_child,
            source_root,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        henka_prefab_create_from_scene(
            prefab_source_scene, source_root, &prefab) != HENKA_SUCCESS ||
        henka_prefab_set_asset_path(prefab, prefab_path) != HENKA_SUCCESS ||
        henka_prefab_save_file(
            prefab, NULL, project_root, prefab_path) != HENKA_SUCCESS ||
        henka_prefab_get_source_id_at(prefab, 0U, &root_source_id) !=
            HENKA_SUCCESS ||
        henka_prefab_get_source_id_at(prefab, 1U, &child_source_id) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }

    root_object = henka_scene_document_object_default();
    (void)snprintf(root_object.name, sizeof(root_object.name),
        "%s", "Placed Prefab Root");
    root_object.transform.position = (henka_vec3){10.0f, 0.0f, 20.0f};
    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_document_add_object(
            document, &root_object, &root_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_scene_document_get_object(document, root_id, &root_object) !=
        HENKA_SUCCESS)
    {
        goto cleanup;
    }
    root_object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    root_object.source.asset_kind = HENKA_SCENE_DOCUMENT_ASSET_PREFAB;
    (void)snprintf(root_object.source.path, sizeof(root_object.source.path),
        "%s", prefab_path);
    root_object.source.prefab_source_id = root_source_id;
    root_object.source.prefab_source_revision =
        henka_prefab_get_revision(prefab);
    root_object.source.prefab_instance_root_id = root_id;
    if (henka_scene_document_set_object(document, &root_object) !=
        HENKA_SUCCESS)
    {
        goto cleanup;
    }

    child_object = henka_scene_document_object_default();
    (void)snprintf(child_object.name, sizeof(child_object.name),
        "%s", "Placed Prefab Child");
    child_object.parent_id = root_id;
    child_object.transform.position = (henka_vec3){14.0f, 5.0f, 26.0f};
    if (henka_scene_document_add_object(
            document, &child_object, &child_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_scene_document_get_object(document, child_id, &child_object) !=
        HENKA_SUCCESS)
    {
        goto cleanup;
    }
    child_object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    child_object.source.asset_kind = HENKA_SCENE_DOCUMENT_ASSET_PREFAB;
    (void)snprintf(child_object.source.path, sizeof(child_object.source.path),
        "%s", prefab_path);
    child_object.source.prefab_instance_root_id = root_id;
    child_object.source.prefab_source_id = child_source_id;
    child_object.source.prefab_source_revision =
        henka_prefab_get_revision(prefab);
    if (henka_scene_document_set_object(document, &child_object) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_scene_document_duplicate_object(
            document, root_id, &second_root_id) != HENKA_SUCCESS ||
        henka_scene_document_get_object(
            document, second_root_id, &root_object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    (void)snprintf(
        root_object.name,
        sizeof(root_object.name),
        "%s",
        "Second Placed Prefab Root");
    root_object.transform.position = (henka_vec3){40.0f, 0.0f, 50.0f};
    root_object.source.prefab_instance_root_id = second_root_id;
    if (henka_scene_document_set_object(document, &root_object) !=
        HENKA_SUCCESS ||
        henka_scene_document_duplicate_object(
            document, child_id, &second_child_id) != HENKA_SUCCESS ||
        henka_scene_document_get_object(
            document, second_child_id, &child_object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    (void)snprintf(
        child_object.name,
        sizeof(child_object.name),
        "%s",
        "Second Placed Prefab Child");
    child_object.parent_id = second_root_id;
    child_object.source.prefab_instance_root_id = second_root_id;
    if (henka_scene_document_set_object(document, &child_object) !=
            HENKA_SUCCESS ||
        henka_scene_document_save_file(
            document, project_root, scene_path) != HENKA_SUCCESS ||
        henka_settings_create(&manifest) != HENKA_SUCCESS ||
        henka_settings_set_int(manifest, "schema_version", 1) !=
            HENKA_SUCCESS ||
        henka_settings_set_string(manifest, "startup_scene", scene_path) !=
            HENKA_SUCCESS ||
        henka_settings_save_file(manifest, manifest_path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    result = sandbox3d_game_authoring_open_project_with_assets(
        project_root,
        assets,
        &loaded_scene,
        &loaded_authoring);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_assets_get_prefab_metadata_for_path(
            assets, prefab_path, &prefab_metadata) != HENKA_SUCCESS ||
        prefab_metadata.type != HENKA_ASSET_TYPE_PREFAB ||
        !prefab_metadata.loaded || prefab_metadata.source_path == NULL ||
        strcmp(prefab_metadata.source_path, prefab_path) != 0)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_entity_for_document_id(
            loaded_authoring, root_id, &loaded_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_entity_for_document_id(
            loaded_authoring, child_id, &loaded_child) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_entity_for_document_id(
            loaded_authoring, second_root_id, &loaded_second_root) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            loaded_authoring, second_child_id, &loaded_second_child) !=
            HENKA_SUCCESS ||
        loaded_second_root == loaded_root ||
        loaded_second_child == loaded_child)
    {
        goto cleanup;
    }
    duplicate_prefab_entity = henka_scene_create_entity_named(
        loaded_scene, "Rejected Prefab Duplicate");
    if (duplicate_prefab_entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_duplicate_entity(
            loaded_authoring,
            loaded_root,
            duplicate_prefab_entity,
            &duplicate_prefab_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        duplicate_prefab_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        goto cleanup;
    }
    henka_scene_destroy_entity(loaded_scene, duplicate_prefab_entity);
    duplicate_prefab_entity = HENKA_INVALID_ENTITY;
    if (henka_scene_get_entity_parent(
            loaded_scene, loaded_child, &loaded_parent) != HENKA_SUCCESS ||
        loaded_parent != loaded_root)
    {
        goto cleanup;
    }
    if (henka_scene_get_entity_info(loaded_scene, loaded_root, &root_info) !=
            HENKA_SUCCESS ||
        henka_scene_get_entity_info(loaded_scene, loaded_child, &child_info) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (strcmp(root_info.name, "Placed Prefab Root") != 0 ||
        strcmp(child_info.name, "Placed Prefab Child") != 0)
    {
        goto cleanup;
    }
    if (henka_scene_get_entity_parent(
            loaded_scene, loaded_second_child, &loaded_second_parent) !=
            HENKA_SUCCESS ||
        loaded_second_parent != loaded_second_root ||
        henka_scene_get_entity_info(
            loaded_scene, loaded_second_root, &root_info) != HENKA_SUCCESS ||
        henka_scene_get_entity_info(
            loaded_scene, loaded_second_child, &child_info) != HENKA_SUCCESS ||
        strcmp(root_info.name, "Second Placed Prefab Root") != 0 ||
        strcmp(child_info.name, "Second Placed Prefab Child") != 0 ||
        henka_scene_get_entity_transform(
            loaded_scene, loaded_second_root, &transform) != HENKA_SUCCESS ||
        transform.position.x != 40.0f || transform.position.z != 50.0f)
    {
        goto cleanup;
    }
    if (henka_scene_get_entity_transform(
            loaded_scene, loaded_root, &transform) != HENKA_SUCCESS ||
        transform.position.x != 10.0f || transform.position.z != 20.0f)
    {
        goto cleanup;
    }
    if (henka_scene_set_entity_local_transform(
            loaded_scene, loaded_child, authored_local_override) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(loaded_authoring, project_root) !=
            HENKA_SUCCESS ||
        henka_scene_document_create(&persisted_document) != HENKA_SUCCESS ||
        henka_scene_document_load_file(
            persisted_document, project_root, scene_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object(
            persisted_document, child_id, &persisted_child_object) !=
            HENKA_SUCCESS ||
        !persisted_child_object.source.prefab_local_transform_override ||
        fabsf(persisted_child_object.source.prefab_local_transform.position.x -
            authored_local_override.position.x) > 0.0001f ||
        fabsf(persisted_child_object.source.prefab_local_transform.position.y -
            authored_local_override.position.y) > 0.0001f ||
        fabsf(persisted_child_object.source.prefab_local_transform.position.z -
            authored_local_override.position.z) > 0.0001f ||
        fabsf(persisted_child_object.source.prefab_local_transform.scale.x -
            authored_local_override.scale.x) > 0.0001f ||
        fabsf(persisted_child_object.source.prefab_local_transform.scale.y -
            authored_local_override.scale.y) > 0.0001f ||
        fabsf(persisted_child_object.source.prefab_local_transform.scale.z -
            authored_local_override.scale.z) > 0.0001f)
    {
        goto cleanup;
    }
    if (henka_scene_set_entity_local_transform(
            loaded_scene, loaded_child, mutated_local_override) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(loaded_authoring, project_root) !=
            HENKA_SUCCESS ||
        henka_scene_get_entity_local_transform(
            loaded_scene, loaded_child, &transform) != HENKA_SUCCESS ||
        fabsf(transform.position.x - authored_local_override.position.x) >
            0.0001f ||
        fabsf(transform.position.y - authored_local_override.position.y) >
            0.0001f ||
        fabsf(transform.position.z - authored_local_override.position.z) >
            0.0001f ||
        fabsf(transform.scale.x - authored_local_override.scale.x) > 0.0001f ||
        fabsf(transform.scale.y - authored_local_override.scale.y) > 0.0001f ||
        fabsf(transform.scale.z - authored_local_override.scale.z) > 0.0001f)
    {
        goto cleanup;
    }
    {
        henka_result save_result;
        henka_result root_capture_result;
        henka_result child_capture_result;
        if (henka_scene_set_entity_transform(
                loaded_scene,
                loaded_root,
                (henka_transform){{30.0f, 31.0f, 32.0f},
                    {0.0f, 0.0f, 0.0f, 1.0f},
                    {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS ||
            henka_scene_set_entity_transform(
                loaded_scene,
                loaded_child,
                (henka_transform){{34.0f, 35.0f, 36.0f},
                    {0.0f, 0.0f, 0.0f, 1.0f},
                    {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        save_result = sandbox3d_game_authoring_save(
            loaded_authoring, project_root);
        root_capture_result = sandbox3d_game_authoring_get_object_for_entity(
            loaded_authoring, loaded_root, &root_id, &root_object);
        child_capture_result = sandbox3d_game_authoring_get_object_for_entity(
            loaded_authoring, loaded_child, &child_id, &child_object);
        if (save_result != HENKA_SUCCESS ||
            root_capture_result != HENKA_SUCCESS ||
            child_capture_result != HENKA_SUCCESS ||
            root_object.transform.position.x != 30.0f ||
            root_object.transform.position.z != 32.0f ||
            child_object.transform.position.x != 34.0f ||
            child_object.transform.position.z != 36.0f)
        {
            goto cleanup;
        }
    }
    if (henka_scene_set_entity_transform(
            loaded_scene,
            loaded_root,
            (henka_transform){{99.0f, 98.0f, 97.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(
            loaded_scene,
            loaded_child,
            HENKA_INVALID_ENTITY,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        henka_scene_set_entity_transform(
            loaded_scene,
            loaded_second_root,
            (henka_transform){{-99.0f, -98.0f, -97.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(
            loaded_scene,
            loaded_second_child,
            HENKA_INVALID_ENTITY,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    reload_result = sandbox3d_game_authoring_load(loaded_authoring, project_root);
    if (reload_result != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            loaded_authoring, root_id, &loaded_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            loaded_authoring, child_id, &loaded_child) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            loaded_scene, loaded_child, &loaded_parent) != HENKA_SUCCESS ||
        loaded_parent != loaded_root ||
        henka_scene_get_entity_transform(
            loaded_scene, loaded_root, &transform) != HENKA_SUCCESS ||
        transform.position.x != 30.0f || transform.position.z != 32.0f ||
        henka_scene_get_entity_transform(
            loaded_scene, loaded_child, &transform) != HENKA_SUCCESS ||
        transform.position.x != 34.0f || transform.position.z != 36.0f ||
        henka_scene_get_entity_parent(
            loaded_scene, loaded_second_child, &loaded_second_parent) !=
            HENKA_SUCCESS ||
        loaded_second_parent != loaded_second_root ||
        henka_scene_get_entity_transform(
            loaded_scene, loaded_second_root, &transform) != HENKA_SUCCESS ||
        transform.position.x != 40.0f || transform.position.z != 50.0f)
    {
        goto cleanup;
    }
    if (henka_scene_set_entity_transform(
            loaded_scene,
            loaded_root,
            (henka_transform){{30.0f, 31.0f, 32.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(
            loaded_scene,
            loaded_child,
            HENKA_INVALID_ENTITY,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        henka_scene_set_entity_transform(
            loaded_scene,
            loaded_second_root,
            (henka_transform){{-99.0f, -98.0f, -97.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(
            loaded_scene,
            loaded_second_child,
            HENKA_INVALID_ENTITY,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        henka_scene_document_get_object(
            document, root_id, &root_object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    root_object.source.prefab_source_revision += 1U;
    if (henka_scene_document_get_object(
            document, child_id, &child_object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    child_object.source.prefab_source_revision =
        root_object.source.prefab_source_revision;
    document_set_result = henka_scene_document_set_object(document, &root_object);
    if (document_set_result == HENKA_SUCCESS)
    {
        document_set_result = henka_scene_document_set_object(
            document, &child_object);
    }
    if (document_set_result == HENKA_SUCCESS &&
        henka_scene_document_get_object(
            document, second_root_id, &root_object) != HENKA_SUCCESS)
    {
        document_set_result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (document_set_result == HENKA_SUCCESS)
    {
        root_object.source.prefab_source_revision += 1U;
        document_set_result = henka_scene_document_set_object(
            document, &root_object);
    }
    if (document_set_result == HENKA_SUCCESS &&
        henka_scene_document_get_object(
            document, second_child_id, &child_object) != HENKA_SUCCESS)
    {
        document_set_result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (document_set_result == HENKA_SUCCESS)
    {
        child_object.source.prefab_source_revision =
            root_object.source.prefab_source_revision;
        document_set_result = henka_scene_document_set_object(
            document, &child_object);
    }
    document_save_result = document_set_result == HENKA_SUCCESS
        ? henka_scene_document_save_file(document, project_root, scene_path)
        : HENKA_ERROR_INVALID_ARGUMENT;
    if (document_set_result != HENKA_SUCCESS ||
        document_save_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    reload_result = sandbox3d_game_authoring_load(loaded_authoring, project_root);
    (void)henka_scene_get_entity_parent(
        loaded_scene, loaded_child, &loaded_parent);
    (void)henka_scene_get_entity_transform(
        loaded_scene, loaded_root, &transform);
    (void)sandbox3d_game_authoring_get_object_for_entity(
        loaded_authoring, loaded_root, &root_id, &root_object);
    if (reload_result == HENKA_SUCCESS ||
        loaded_parent != HENKA_INVALID_ENTITY ||
        transform.position.x != 30.0f || transform.position.z != 32.0f ||
        root_object.source.prefab_source_revision != 1U)
    {
        goto cleanup;
    }
    (void)henka_scene_get_entity_parent(
        loaded_scene, loaded_second_child, &loaded_second_parent);
    (void)henka_scene_get_entity_transform(
        loaded_scene, loaded_second_root, &transform);
    if (loaded_second_parent != HENKA_INVALID_ENTITY ||
        transform.position.x != -99.0f || transform.position.z != -97.0f)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(loaded_authoring);
    loaded_authoring = NULL;
    henka_scene_destroy(loaded_scene);
    loaded_scene = NULL;
    if (henka_assets_get_prefab_metadata_for_path(
            assets, prefab_path, &prefab_metadata) != HENKA_SUCCESS ||
        prefab_metadata.type != HENKA_ASSET_TYPE_PREFAB ||
        !prefab_metadata.loaded)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    if (duplicate_prefab_entity != HENKA_INVALID_ENTITY &&
        loaded_scene != NULL &&
        henka_scene_is_entity_valid(loaded_scene, duplicate_prefab_entity))
    {
        henka_scene_destroy_entity(loaded_scene, duplicate_prefab_entity);
    }
    sandbox3d_game_authoring_destroy(loaded_authoring);
    henka_scene_destroy(loaded_scene);
    henka_settings_destroy(manifest);
    henka_scene_document_destroy(persisted_document);
    henka_scene_document_destroy(document);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(prefab_source_scene);
    henka_engine_destroy(engine);
    (void)remove(manifest_path);
    (void)remove(scene_file_path);
    (void)remove(prefab_file_path);
    return success;
}

static bool test_manager_material_asset_persists_by_identity(bool terrain)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "manager_material_persistence.hscene";
    const char* material_identity = terrain ? "terrain-persistence.material" : "materials/runtime-persistence";
    henka_engine_config config;
    henka_engine* engine = NULL;
    henka_asset_manager* assets = NULL;
    henka_shader* shader = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_material_asset* asset = NULL;
    const henka_material_asset* loaded_asset = NULL;
    henka_material material = henka_material_default();
    henka_material loaded_material = henka_material_default();
    henka_asset_metadata metadata;
    henka_scene_document_object object;
    henka_camera camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        4.0f / 3.0f,
        0.1f,
        100.0f);
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_entity loaded_entity = HENKA_INVALID_ENTITY;
    uint64_t material_revision = 0U;
    bool material_overridden = true;
    size_t refreshed_count = 0U;
    bool success = false;

    memset(&config, 0, sizeof(config));
    config.application_name = "Henka Manager Material Persistence Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL)
    {
        goto cleanup;
    }
    if (henka_assets_load_shader(
            assets,
            "assets/shaders/basic_lit.vert",
            "assets/shaders/basic_lit.frag",
            &shader) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    material.shader = shader;
    material.base_color = (henka_vec4){0.18f, 0.37f, 0.63f, 1.0f};
    material.roughness = 0.42f;
    if (terrain)
    {
        material.terrain_layers_enabled=true;
        material.terrain_layers[2].texture_scale_meters=0.375f;
        material.terrain_layers[2].base_color.y=0.42f;
        if (henka_assets_save_native_material_file(assets,project_root,material_identity,&material)!=HENKA_SUCCESS ||
            henka_assets_load_native_material_asset(assets,project_root,material_identity,&material,&asset)!=HENKA_SUCCESS)
            goto cleanup;
    }
    else if (henka_assets_adopt_runtime_material(
            assets,
            material_identity,
            &material,
            &asset) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (asset == NULL)
    {
        goto cleanup;
    }
    if (henka_assets_get_material_metadata(assets, asset, &metadata) != HENKA_SUCCESS ||
        metadata.source_path == NULL ||
        strcmp(metadata.source_path, material_identity) != 0)
    {
        goto cleanup;
    }
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    entity = henka_scene_create_entity_named(scene, "Material Identity");
    if (entity == HENKA_INVALID_ENTITY)
    {
        goto cleanup;
    }
    if (henka_scene_set_entity_material_asset(scene, entity, asset) != HENKA_SUCCESS ||
        henka_assets_refresh_scene_material_bindings(
            assets,
            scene,
            &refreshed_count) != HENKA_SUCCESS ||
        refreshed_count != 1U)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_create_with_engine(
            scene,
            relative_path,
            engine,
            &authoring) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_register_entity(
            authoring,
            entity,
            &object_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            entity,
            &object_id,
            &object) != HENKA_SUCCESS ||
        strcmp(object.renderer.material_path, material_identity) != 0 ||
        object.renderer.material_override)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_load(authoring, project_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_entity_for_document_id(
            authoring,
            object_id,
            &loaded_entity) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_scene_get_entity_material_asset(
            scene,
            loaded_entity,
            &loaded_asset) != HENKA_SUCCESS ||
        henka_scene_get_entity_material_asset_state(
            scene,
            loaded_entity,
            &material_revision,
            &material_overridden) != HENKA_SUCCESS ||
        henka_scene_get_entity_material(scene, loaded_entity, &loaded_material) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            loaded_entity,
            &object_id,
            &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    if (terrain)
    {
        if (!henka_material_terrain_layers_equal(&loaded_material,&material))
            goto cleanup;
        henka_entity unsupported = henka_scene_create_entity_named(scene,"Unsupported Terrain Layer Override");
        henka_scene_document_id rejected_id=HENKA_INVALID_SCENE_DOCUMENT_ID;
        henka_material overridden=loaded_material;
        overridden.terrain_layers[2].texture_scale_meters=0.75f;
        if (unsupported==HENKA_INVALID_ENTITY ||
            henka_scene_apply_material_asset_override(scene,unsupported,asset,overridden)!=HENKA_SUCCESS ||
            sandbox3d_game_authoring_register_entity(authoring,unsupported,&rejected_id)!=HENKA_ERROR_INVALID_ARGUMENT ||
            rejected_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
            goto cleanup;
        henka_scene_destroy_entity(scene,unsupported);
    }
    success = loaded_asset == asset &&
        material_revision == 1U &&
        !material_overridden &&
        loaded_material.base_color.x == material.base_color.x &&
        loaded_material.base_color.y == material.base_color.y &&
        loaded_material.base_color.z == material.base_color.z &&
        loaded_material.roughness == material.roughness &&
        strcmp(object.renderer.material_path, material_identity) == 0 &&
        !object.renderer.material_override;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    (void)remove("build/test_tmp/henka.project");
    (void)remove("build/test_tmp/manager_material_persistence.hscene");
    if (terrain) (void)remove("build/test_tmp/terrain-persistence.material");
    return success;
}

static bool test_manager_material_instance_persists_by_identity(bool project_texture, bool custom_descriptor)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "manager_material_instance_persistence.hscene";
    const char* material_identity = "materials/runtime-instance-persistence";
    const char* project_path = "build/test_tmp/project-override.ppm";
    const char* texture_path = project_texture ? "project-override.ppm" : "assets/textures/cube_albedo.png";
    henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();
    henka_engine_config config;
    henka_engine* engine = NULL;
    henka_asset_manager* assets = NULL;
    henka_shader* shader = NULL;
    henka_texture* override_texture = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_material_asset* asset = NULL;
    const henka_material_asset* loaded_asset = NULL;
    henka_material material = henka_material_default();
    henka_material instance_material = henka_material_default();
    henka_material loaded_material = henka_material_default();
    henka_material_instance instance;
    henka_asset_metadata metadata;
    henka_asset_metadata texture_metadata;
    henka_scene_document_object object;
    henka_camera camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        4.0f / 3.0f,
        0.1f,
        100.0f);
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_entity loaded_entity = HENKA_INVALID_ENTITY;
    uint64_t material_revision = 0U;
    bool material_overridden = false;
    size_t refreshed_count = 0U;
    bool success = false;

    if (custom_descriptor)
    {
        descriptor.vertical_flip = true;
        descriptor.wrap_v = HENKA_TEXTURE_WRAP_MIRRORED_REPEAT;
        descriptor.anisotropy = 2.5f;
    }
    memset(&config, 0, sizeof(config));
    config.application_name = "Henka Manager Material Instance Persistence Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    if (project_texture)
    {
        static const char ppm[] = "P6\n2 1\n255\n\xff\x00\x00\x00\xff\x00";
        FILE* file = NULL;
        config.user_data_base_path = project_root;
#if defined(_WIN32)
        if (fopen_s(&file, project_path, "wb") != 0) file = NULL;
#else
        file = fopen(project_path,"wb");
#endif
        if (file == NULL) goto cleanup;
        const bool written = fwrite(ppm,1U,sizeof(ppm)-1U,file)==sizeof(ppm)-1U;
        if (fclose(file)!=0 || !written) goto cleanup;
    }
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL ||
        henka_assets_load_shader(
            assets,
            "assets/shaders/basic_lit.vert",
            "assets/shaders/basic_lit.frag",
            &shader) != HENKA_SUCCESS ||
        henka_assets_load_project_texture(assets, project_texture ? project_root : NULL,
            texture_path, &descriptor, &override_texture) != HENKA_SUCCESS ||
        henka_assets_get_texture_metadata(
            assets,
            override_texture,
            &texture_metadata) != HENKA_SUCCESS ||
        texture_metadata.source_path == NULL ||
        (project_texture && (!texture_metadata.loaded || texture_metadata.fallback ||
            !texture_metadata.source_root || strcmp(texture_metadata.source_root,project_root)!=0)))
    {
        goto cleanup;
    }
    material.shader = shader;
    material.base_color = (henka_vec4){0.12f, 0.24f, 0.36f, 1.0f};
    material.roughness = 0.78f;
    material.base_color_texture = henka_assets_get_white_texture(assets);
    material.use_texture = true;
    if (henka_assets_adopt_runtime_material(
            assets,
            material_identity,
            &material,
            &asset) != HENKA_SUCCESS ||
        asset == NULL ||
        henka_assets_get_material_metadata(assets, asset, &metadata) != HENKA_SUCCESS ||
        metadata.source_path == NULL ||
        strcmp(metadata.source_path, material_identity) != 0)
    {
        goto cleanup;
    }
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    entity = henka_scene_create_entity_named(scene, "Material Instance Identity");
    if (entity == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_material_asset(scene, entity, asset) != HENKA_SUCCESS ||
        henka_assets_refresh_scene_material_bindings(
            assets,
            scene,
            &refreshed_count) != HENKA_SUCCESS ||
        refreshed_count != 1U ||
        henka_assets_create_material_instance(asset, &instance) != HENKA_SUCCESS ||
        henka_assets_material_instance_set_vec4(
            &instance,
            HENKA_MATERIAL_INSTANCE_BASE_COLOR,
            (henka_vec4){0.81f, 0.23f, 0.17f, 1.0f}) != HENKA_SUCCESS ||
        henka_assets_material_instance_set_float(
            &instance,
            HENKA_MATERIAL_INSTANCE_ROUGHNESS,
            0.21f) != HENKA_SUCCESS ||
        henka_assets_material_instance_set_texture(
            &instance,
            HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR,
            override_texture) != HENKA_SUCCESS ||
        henka_assets_get_material_instance_material(
            &instance,
            &instance_material) != HENKA_SUCCESS ||
        henka_assets_apply_material_instance_to_entity(
            &instance,
            scene,
            entity) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_create_with_engine(
            scene,
            relative_path,
            engine,
            &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring,
            entity,
            &object_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            entity,
            &object_id,
            &object) != HENKA_SUCCESS ||
        strcmp(object.renderer.material_path, material_identity) != 0 ||
        !object.renderer.material_override ||
        object.renderer.base_color.x != instance_material.base_color.x ||
        object.renderer.base_color.y != instance_material.base_color.y ||
        object.renderer.base_color.z != instance_material.base_color.z ||
        object.renderer.roughness != instance_material.roughness ||
        (object.renderer.texture_override_mask &
            HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR) == 0U ||
        strcmp(
            object.renderer.base_color_texture_path,
            texture_metadata.source_path) != 0 ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring,
            object_id,
            &loaded_entity) != HENKA_SUCCESS ||
        henka_scene_get_entity_material_asset(
            scene,
            loaded_entity,
            &loaded_asset) != HENKA_SUCCESS ||
        henka_scene_get_entity_material_asset_state(
            scene,
            loaded_entity,
            &material_revision,
            &material_overridden) != HENKA_SUCCESS ||
        henka_scene_get_entity_material(
            scene,
            loaded_entity,
            &loaded_material) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            loaded_entity,
            &object_id,
            &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    success = loaded_asset == asset &&
        material_revision == 0U &&
        material_overridden &&
        loaded_material.base_color.x == instance_material.base_color.x &&
        loaded_material.base_color.y == instance_material.base_color.y &&
        loaded_material.base_color.z == instance_material.base_color.z &&
        loaded_material.roughness == instance_material.roughness &&
        loaded_material.base_color_texture == override_texture &&
        object.renderer.texture_descriptor_mask ==
            (custom_descriptor ? HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR : 0U) &&
        (!custom_descriptor || henka_texture_descriptor_equal(&descriptor, &object.renderer.texture_descriptors[0])) &&
        loaded_material.use_texture == material.use_texture &&
        strcmp(object.renderer.material_path, material_identity) == 0 &&
        object.renderer.material_override;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    if (project_texture) (void)remove(project_path);
    (void)remove("build/test_tmp/henka.project");
    (void)remove("build/test_tmp/manager_material_instance_persistence.hscene");
    return success;
}

static bool test_prefab_copy_file(
    const char* source_path,
    const char* destination_path)
{
    FILE* source = NULL;
    FILE* destination = NULL;
    unsigned char buffer[4096];
    size_t count;
    bool copied = true;

    if (source_path == NULL || destination_path == NULL)
    {
        return false;
    }

#if defined(_WIN32)
    if (fopen_s(&source, source_path, "rb") != 0)
    {
        source = NULL;
    }
    if (fopen_s(&destination, destination_path, "wb") != 0)
    {
        destination = NULL;
    }
#else
    source = fopen(source_path, "rb");
    destination = fopen(destination_path, "wb");
#endif

    if (source == NULL || destination == NULL)
    {
        if (source != NULL)
        {
            (void)fclose(source);
        }
        if (destination != NULL)
        {
            (void)fclose(destination);
        }
        return false;
    }

    while ((count = fread(buffer, 1U, sizeof(buffer), source)) > 0U)
    {
        if (fwrite(buffer, 1U, count, destination) != count)
        {
            copied = false;
            break;
        }
    }

    if (ferror(source))
    {
        copied = false;
    }
    if (fclose(source) != 0)
    {
        copied = false;
    }
    if (fclose(destination) != 0)
    {
        copied = false;
    }

    return copied;
}

static bool test_prefab_write_text_file(const char* path, const char* text)
{
    FILE* file = NULL;
    size_t length;
    bool wrote_all;

    if (path == NULL || text == NULL)
    {
        return false;
    }
#if defined(_WIN32)
    if (fopen_s(&file, path, "wb") != 0)
    {
        file = NULL;
    }
#else
    file = fopen(path, "wb");
#endif
    if (file == NULL)
    {
        return false;
    }
    length = strlen(text);
    wrote_all = fwrite(text, 1U, length, file) == length && !ferror(file);
    if (fclose(file) != 0)
    {
        wrote_all = false;
    }
    return wrote_all;
}

static bool test_prefab_material_override_persists_through_authoring(void)
{
    const char* project_root = "build/test_tmp";
    const char* scene_path = "prefab_material_override_persistence.hscene";
    const char* prefab_identity =
        "prefab_material_override_persistence.hprefab";
    const char* vertex_shader_path =
        "build/test_tmp/prefab_material_override_test.vert";
    const char* fragment_shader_path =
        "build/test_tmp/prefab_material_override_test.frag";
    const char* material_gltf_path =
        "build/test_tmp/prefab_material_override_test.gltf";
    const char* material_identity = "prefab_material_override_test.gltf";
    static const char* material_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,"
        "\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[{\"name\":\"Prefab Authoring Source Material\","
        "\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.16,0.28,0.44,1.0],"
        "\"metallicFactor\":0.0,\"roughnessFactor\":0.63}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
        "\"material\":0}]}]}";
    henka_engine_config config;
    henka_engine* engine = NULL;
    henka_asset_manager* assets = NULL;
    henka_shader* shader = NULL;
    henka_material_asset* material_asset = NULL;
    const henka_material_asset* loaded_asset = NULL;
    henka_scene* source_scene = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_prefab* prefab = NULL;
    henka_scene_document* persisted_document = NULL;
    henka_material source_material = henka_material_default();
    henka_material override_material = henka_material_default();
    henka_material mutated_material = henka_material_default();
    henka_material loaded_material = henka_material_default();
    henka_scene_document_object persisted_object;
    henka_scene_document_object loaded_object;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity placed_root = HENKA_INVALID_ENTITY;
    henka_entity loaded_root = HENKA_INVALID_ENTITY;
    henka_scene_document_id placed_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    uint64_t material_revision = 0U;
    bool material_overridden = false;
    size_t refreshed_count = 0U;
    bool success = false;

    (void)remove("build/test_tmp/prefab_material_override_persistence.hscene");
    (void)remove("build/test_tmp/prefab_material_override_persistence.hprefab");
    (void)remove(vertex_shader_path);
    (void)remove(fragment_shader_path);
    (void)remove(material_gltf_path);
    (void)remove("build/test_tmp/henka.project");

    if (!test_prefab_copy_file(
            "assets/shaders/basic_lit.vert",
            vertex_shader_path) ||
        !test_prefab_copy_file(
            "assets/shaders/basic_lit.frag",
            fragment_shader_path) ||
        !test_prefab_write_text_file(
            material_gltf_path,
            material_gltf))
    {
        goto cleanup;
    }

    memset(&config, 0, sizeof(config));
    config.application_name = "Henka Prefab Material Authoring Persistence Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL ||
        henka_assets_load_shader(
            assets,
            "prefab_material_override_test.vert",
            "prefab_material_override_test.frag",
            &shader) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    if (henka_assets_load_gltf_material_asset(
            assets,
            material_identity,
            shader,
            &material_asset) != HENKA_SUCCESS ||
        material_asset == NULL ||
        henka_assets_get_material_asset_material(
            material_asset,
            &source_material) != HENKA_SUCCESS ||
        henka_scene_create(&source_scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    source_root = henka_scene_create_entity_named(
        source_scene, "Prefab Material Persistence Root");
    if (source_root == HENKA_INVALID_ENTITY) goto cleanup;
    if (henka_scene_set_entity_material_asset(
            source_scene, source_root, material_asset) != HENKA_SUCCESS)
        goto cleanup;
    if (henka_assets_refresh_scene_material_bindings(
            assets, source_scene, &refreshed_count) != HENKA_SUCCESS ||
        refreshed_count != 1U)
        goto cleanup;
    if (henka_prefab_create_from_scene(
            source_scene, source_root, &prefab) != HENKA_SUCCESS)
        goto cleanup;
    if (henka_prefab_set_asset_path(prefab, prefab_identity) != HENKA_SUCCESS)
        goto cleanup;
    if (henka_prefab_save_file(
            prefab, assets, project_root, prefab_identity) != HENKA_SUCCESS)
        goto cleanup;
    if (henka_scene_create(&scene) != HENKA_SUCCESS)
        goto cleanup;
    if (sandbox3d_game_authoring_create_with_engine(
            scene, scene_path, engine, &authoring) != HENKA_SUCCESS)
        goto cleanup;
    if (sandbox3d_game_authoring_instantiate_prefab_asset(
            authoring,
            prefab_identity,
            henka_transform_identity(),
            &placed_root) != HENKA_SUCCESS)
        goto cleanup;
    if (placed_root == HENKA_INVALID_ENTITY)
        goto cleanup;
    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            placed_root,
            &placed_id,
            &loaded_object) != HENKA_SUCCESS)
        goto cleanup;
    if (placed_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
        goto cleanup;
    if (loaded_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
        goto cleanup;

    override_material = source_material;
    override_material.base_color = (henka_vec4){0.91f, 0.33f, 0.14f, 1.0f};
    override_material.roughness = 0.19f;
    if (henka_scene_apply_material_asset_override(
            scene,
            placed_root,
            material_asset,
            override_material) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        henka_scene_document_create(&persisted_document) != HENKA_SUCCESS ||
        henka_scene_document_load_file(
            persisted_document, project_root, scene_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object(
            persisted_document, placed_id, &persisted_object) != HENKA_SUCCESS ||
        persisted_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        persisted_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        !persisted_object.renderer.material_override ||
        strcmp(persisted_object.renderer.material_path, material_identity) != 0 ||
        fabsf(persisted_object.renderer.base_color.x -
            override_material.base_color.x) > 0.0001f ||
        fabsf(persisted_object.renderer.roughness -
            override_material.roughness) > 0.0001f)
    {
        goto cleanup;
    }

    mutated_material = source_material;
    mutated_material.base_color = (henka_vec4){0.02f, 0.04f, 0.06f, 1.0f};
    mutated_material.roughness = 0.97f;
    if (henka_scene_apply_material_asset_override(
            scene,
            placed_root,
            material_asset,
            mutated_material) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, placed_id, &loaded_root) != HENKA_SUCCESS ||
        loaded_root == HENKA_INVALID_ENTITY ||
        henka_scene_get_entity_material_asset(
            scene, loaded_root, &loaded_asset) != HENKA_SUCCESS ||
        loaded_asset != material_asset ||
        henka_scene_get_entity_material_asset_state(
            scene,
            loaded_root,
            &material_revision,
            &material_overridden) != HENKA_SUCCESS ||
        !material_overridden || material_revision != 0U ||
        henka_scene_get_entity_material(
            scene, loaded_root, &loaded_material) != HENKA_SUCCESS ||
        fabsf(loaded_material.base_color.x -
            override_material.base_color.x) > 0.0001f ||
        fabsf(loaded_material.base_color.y -
            override_material.base_color.y) > 0.0001f ||
        fabsf(loaded_material.base_color.z -
            override_material.base_color.z) > 0.0001f ||
        fabsf(loaded_material.roughness - override_material.roughness) >
            0.0001f ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            loaded_root,
            &placed_id,
            &loaded_object) != HENKA_SUCCESS ||
        !loaded_object.renderer.material_override ||
        strcmp(loaded_object.renderer.material_path, material_identity) != 0)
    {
        goto cleanup;
    }

    success = true;

cleanup:
    henka_scene_document_destroy(persisted_document);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(source_scene);
    henka_engine_destroy(engine);
    (void)remove("build/test_tmp/henka.project");
    (void)remove("build/test_tmp/prefab_material_override_persistence.hscene");
    (void)remove("build/test_tmp/prefab_material_override_persistence.hprefab");
    (void)remove(vertex_shader_path);
    (void)remove(fragment_shader_path);
    (void)remove(material_gltf_path);
    return success;
}

static bool test_unpack_prefab_instance_persists_as_ordinary_objects(void)
{
    const char* project_root = "build/test_tmp";
    const char* scene_path = "prefab_unpack_persistence.hscene";
    const char* prefab_path = "prefab_unpack_persistence.hprefab";
    henka_engine_config config;
    henka_engine* engine = NULL;
    henka_scene* source_scene = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_prefab* prefab = NULL;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity source_child = HENKA_INVALID_ENTITY;
    henka_entity first_root = HENKA_INVALID_ENTITY;
    henka_entity first_child = HENKA_INVALID_ENTITY;
    henka_entity second_root = HENKA_INVALID_ENTITY;
    henka_entity reloaded_root = HENKA_INVALID_ENTITY;
    henka_entity reloaded_child = HENKA_INVALID_ENTITY;
    henka_entity reloaded_second_root = HENKA_INVALID_ENTITY;
    henka_entity parent = HENKA_INVALID_ENTITY;
    henka_scene_document_id first_root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id first_child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id second_root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object first_root_object;
    henka_scene_document_object first_child_object;
    henka_scene_document_object second_root_object;
    henka_transform authored_local = henka_transform_identity();
    henka_transform mutated_local = henka_transform_identity();
    henka_transform reloaded_local;
    size_t child_count = 0U;
    bool success = false;

    (void)remove("build/test_tmp/prefab_unpack_persistence.hscene");
    (void)remove("build/test_tmp/prefab_unpack_persistence.hprefab");
    (void)remove("build/test_tmp/henka.project");

    memset(&config, 0, sizeof(config));
    config.application_name = "Henka Prefab Durable Unpack Persistence Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_scene_create(&source_scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    source_root = henka_scene_create_entity_named(
        source_scene, "Unpack Persistence Root");
    source_child = henka_scene_create_entity_named(
        source_scene, "Unpack Persistence Child");
    if (source_root == HENKA_INVALID_ENTITY ||
        source_child == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_parent(
            source_scene,
            source_child,
            source_root,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        henka_prefab_create_from_scene(
            source_scene, source_root, &prefab) != HENKA_SUCCESS ||
        henka_prefab_set_asset_path(prefab, prefab_path) != HENKA_SUCCESS ||
        henka_prefab_save_file(
            prefab, NULL, project_root, prefab_path) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_with_engine(
            scene, scene_path, engine, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_instantiate_prefab_asset(
            authoring,
            prefab_path,
            henka_transform_identity(),
            &first_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_instantiate_prefab_asset(
            authoring,
            prefab_path,
            (henka_transform){{8.0f, 0.0f, 0.0f},
                {0.0f, 0.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f}},
            &second_root) != HENKA_SUCCESS ||
        first_root == HENKA_INVALID_ENTITY ||
        second_root == HENKA_INVALID_ENTITY ||
        first_root == second_root ||
        henka_scene_get_entity_child_count(
            scene, first_root, &child_count) != HENKA_SUCCESS ||
        child_count != 1U ||
        henka_scene_get_entity_child_at_index(
            scene, first_root, 0U, &first_child) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            first_root,
            &first_root_id,
            &first_root_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            first_child,
            &first_child_id,
            &first_child_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            second_root,
            &second_root_id,
            &second_root_object) != HENKA_SUCCESS ||
        first_root_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        first_child_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        second_root_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
    {
        goto cleanup;
    }

    authored_local.position = (henka_vec3){2.5f, 3.5f, -4.5f};
    authored_local.scale = (henka_vec3){1.25f, 1.5f, 1.75f};
    if (henka_scene_set_entity_local_transform(
            scene, first_child, authored_local) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_unpack_prefab_instance(
            authoring, first_child) != HENKA_SUCCESS ||
        !henka_scene_is_entity_valid(scene, first_root) ||
        !henka_scene_is_entity_valid(scene, first_child) ||
        !henka_scene_is_entity_valid(scene, second_root) ||
        henka_scene_get_entity_parent(
            scene, first_child, &parent) != HENKA_SUCCESS ||
        parent != first_root ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            first_root,
            &first_root_id,
            &first_root_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            first_child,
            &first_child_id,
            &first_child_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            second_root,
            &second_root_id,
            &second_root_object) != HENKA_SUCCESS ||
        first_root_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_NONE ||
        first_child_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_NONE ||
        first_child_object.parent_id != first_root_id ||
        fabsf(first_child_object.transform.position.x -
            authored_local.position.x) > 0.0001f ||
        fabsf(first_child_object.transform.position.y -
            authored_local.position.y) > 0.0001f ||
        fabsf(first_child_object.transform.position.z -
            authored_local.position.z) > 0.0001f ||
        second_root_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        second_root_object.source.asset_kind !=
            HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        sandbox3d_game_authoring_unpack_prefab_instance(
            authoring, first_child) != HENKA_ERROR_INVALID_ARGUMENT)
    {
        goto cleanup;
    }

    if (sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    mutated_local = authored_local;
    mutated_local.position = (henka_vec3){-9.0f, -8.0f, -7.0f};
    if (henka_scene_set_entity_local_transform(
            scene, first_child, mutated_local) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, first_root_id, &reloaded_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, first_child_id, &reloaded_child) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, second_root_id, &reloaded_second_root) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            scene, reloaded_child, &parent) != HENKA_SUCCESS ||
        parent != reloaded_root ||
        henka_scene_get_entity_local_transform(
            scene, reloaded_child, &reloaded_local) != HENKA_SUCCESS ||
        fabsf(reloaded_local.position.x - authored_local.position.x) > 0.0001f ||
        fabsf(reloaded_local.position.y - authored_local.position.y) > 0.0001f ||
        fabsf(reloaded_local.position.z - authored_local.position.z) > 0.0001f ||
        fabsf(reloaded_local.scale.x - authored_local.scale.x) > 0.0001f ||
        fabsf(reloaded_local.scale.y - authored_local.scale.y) > 0.0001f ||
        fabsf(reloaded_local.scale.z - authored_local.scale.z) > 0.0001f ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            reloaded_root,
            &first_root_id,
            &first_root_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            reloaded_child,
            &first_child_id,
            &first_child_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            reloaded_second_root,
            &second_root_id,
            &second_root_object) != HENKA_SUCCESS ||
        first_root_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_NONE ||
        first_child_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_NONE ||
        first_child_object.parent_id != first_root_id ||
        second_root_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        second_root_object.source.asset_kind !=
            HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
    {
        goto cleanup;
    }

    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(source_scene);
    henka_engine_destroy(engine);
    (void)remove("build/test_tmp/henka.project");
    (void)remove("build/test_tmp/prefab_unpack_persistence.hscene");
    (void)remove("build/test_tmp/prefab_unpack_persistence.hprefab");
    return success;
}
static bool test_prefab_apply_revert_participates_in_history(void)
{
    const char* project_root = "build/test_tmp";
    const char* scene_path = "prefab_apply_revert_history.hscene";
    const char* prefab_path = "prefab_apply_revert_history.hprefab";
    const char* vertex_shader_path =
        "build/test_tmp/prefab_apply_revert_history.vert";
    const char* fragment_shader_path =
        "build/test_tmp/prefab_apply_revert_history.frag";
    const char* material_gltf_path =
        "build/test_tmp/prefab_apply_revert_history.gltf";
    const char* material_identity = "prefab_apply_revert_history.gltf";
    static const char* material_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,"
        "\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[{\"name\":\"Prefab Apply Revert Source Material\","
        "\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.18,0.31,0.47,1.0],"
        "\"metallicFactor\":0.0,\"roughnessFactor\":0.68}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
        "\"material\":0}]}]}";
    henka_engine_config config;
    henka_engine* engine = NULL;
    henka_asset_manager* assets = NULL;
    henka_shader* shader = NULL;
    henka_material_asset* material_asset = NULL;
    henka_scene* source_scene = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_prefab* prefab = NULL;
    henka_material source_material = henka_material_default();
    henka_material edited_material = henka_material_default();
    henka_material observed_material = henka_material_default();
    henka_scene_document_object object;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity source_child = HENKA_INVALID_ENTITY;
    henka_entity placed_root = HENKA_INVALID_ENTITY;
    henka_entity placed_child = HENKA_INVALID_ENTITY;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_transform source_local = henka_transform_identity();
    henka_transform edited_local = henka_transform_identity();
    henka_transform observed_local;
    uint64_t material_revision = 0U;
    bool material_overridden = false;
    size_t child_count = 0U;
    size_t refreshed_count = 0U;
    bool success = false;

    (void)remove("build/test_tmp/prefab_apply_revert_history.hscene");
    (void)remove("build/test_tmp/prefab_apply_revert_history.hprefab");
    (void)remove(vertex_shader_path);
    (void)remove(fragment_shader_path);
    (void)remove(material_gltf_path);
    (void)remove("build/test_tmp/henka.project");

    if (!test_prefab_copy_file(
            "assets/shaders/basic_lit.vert",
            vertex_shader_path) ||
        !test_prefab_copy_file(
            "assets/shaders/basic_lit.frag",
            fragment_shader_path) ||
        !test_prefab_write_text_file(
            material_gltf_path,
            material_gltf))
    {
        goto cleanup;
    }

    memset(&config, 0, sizeof(config));
    config.application_name = "Henka Prefab Apply Revert History Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL ||
        henka_assets_load_shader(
            assets,
            "prefab_apply_revert_history.vert",
            "prefab_apply_revert_history.frag",
            &shader) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    if (henka_assets_load_gltf_material_asset(
            assets,
            material_identity,
            shader,
            &material_asset) != HENKA_SUCCESS ||
        material_asset == NULL ||
        henka_assets_get_material_asset_material(
            material_asset,
            &source_material) != HENKA_SUCCESS ||
        henka_scene_create(&source_scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    source_root = henka_scene_create_entity_named(
        source_scene, "Apply Revert Root");
    source_child = henka_scene_create_entity_named(
        source_scene, "Apply Revert Child");
    source_local.position = (henka_vec3){1.0f, 2.0f, 3.0f};
    source_local.scale = (henka_vec3){1.0f, 1.0f, 1.0f};
    if (source_root == HENKA_INVALID_ENTITY ||
        source_child == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_parent(
            source_scene,
            source_child,
            source_root,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        henka_scene_set_entity_local_transform(
            source_scene, source_child, source_local) != HENKA_SUCCESS ||
        henka_scene_set_entity_material_asset(
            source_scene, source_child, material_asset) != HENKA_SUCCESS ||
        henka_assets_refresh_scene_material_bindings(
            assets, source_scene, &refreshed_count) != HENKA_SUCCESS ||
        refreshed_count != 1U ||
        henka_prefab_create_from_scene(
            source_scene, source_root, &prefab) != HENKA_SUCCESS ||
        henka_prefab_set_asset_path(prefab, prefab_path) != HENKA_SUCCESS ||
        henka_prefab_save_file(
            prefab, assets, project_root, prefab_path) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_with_engine(
            scene, scene_path, engine, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_instantiate_prefab_asset(
            authoring,
            prefab_path,
            henka_transform_identity(),
            &placed_root) != HENKA_SUCCESS ||
        henka_scene_get_entity_child_count(
            scene, placed_root, &child_count) != HENKA_SUCCESS ||
        child_count != 1U ||
        henka_scene_get_entity_child_at_index(
            scene, placed_root, 0U, &placed_child) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            placed_child,
            &child_id,
            &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    edited_local = source_local;
    edited_local.position = (henka_vec3){4.0f, 5.0f, -6.0f};
    edited_local.scale = (henka_vec3){1.25f, 1.5f, 1.75f};
    edited_material = source_material;
    edited_material.base_color =
        (henka_vec4){0.92f, 0.27f, 0.11f, 1.0f};
    edited_material.roughness = 0.23f;

    if (henka_scene_set_entity_local_transform(
            scene, placed_child, edited_local) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_scene_apply_material_asset_override(
            scene,
            placed_child,
            material_asset,
            edited_material) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_apply_prefab_instance_edits(
            authoring, placed_child) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            placed_child,
            &child_id,
            &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (!object.source.prefab_local_transform_override ||
        fabsf(object.source.prefab_local_transform.position.x -
            edited_local.position.x) > 0.0001f ||
        fabsf(object.source.prefab_local_transform.position.y -
            edited_local.position.y) > 0.0001f ||
        fabsf(object.source.prefab_local_transform.position.z -
            edited_local.position.z) > 0.0001f ||
        !object.renderer.material_override ||
        strcmp(object.renderer.material_path, material_identity) != 0 ||
        !sandbox3d_game_authoring_can_undo(authoring))
    {
        goto cleanup;
    }

    if (sandbox3d_game_authoring_revert_prefab_instance_edits(
            authoring, placed_child) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            placed_child,
            &child_id,
            &object) != HENKA_SUCCESS ||
        object.source.prefab_local_transform_override ||
        object.renderer.material_override ||
        henka_scene_get_entity_local_transform(
            scene, placed_child, &observed_local) != HENKA_SUCCESS ||
        fabsf(observed_local.position.x - source_local.position.x) > 0.0001f ||
        fabsf(observed_local.position.y - source_local.position.y) > 0.0001f ||
        fabsf(observed_local.position.z - source_local.position.z) > 0.0001f ||
        henka_scene_get_entity_material_asset_state(
            scene,
            placed_child,
            &material_revision,
            &material_overridden) != HENKA_SUCCESS ||
        material_overridden ||
        henka_scene_get_entity_material(
            scene, placed_child, &observed_material) != HENKA_SUCCESS ||
        fabsf(observed_material.base_color.x -
            source_material.base_color.x) > 0.0001f ||
        fabsf(observed_material.roughness -
            source_material.roughness) > 0.0001f)
    {
        goto cleanup;
    }

    /* Undo Revert -> explicit instance override is restored. */
    if (sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            placed_child,
            &child_id,
            &object) != HENKA_SUCCESS ||
        !object.source.prefab_local_transform_override ||
        !object.renderer.material_override ||
        henka_scene_get_entity_local_transform(
            scene, placed_child, &observed_local) != HENKA_SUCCESS ||
        fabsf(observed_local.position.x - edited_local.position.x) > 0.0001f ||
        fabsf(observed_local.position.y - edited_local.position.y) > 0.0001f ||
        fabsf(observed_local.position.z - edited_local.position.z) > 0.0001f ||
        henka_scene_get_entity_material_asset_state(
            scene,
            placed_child,
            &material_revision,
            &material_overridden) != HENKA_SUCCESS ||
        !material_overridden ||
        henka_scene_get_entity_material(
            scene, placed_child, &observed_material) != HENKA_SUCCESS ||
        fabsf(observed_material.base_color.x -
            edited_material.base_color.x) > 0.0001f ||
        fabsf(observed_material.roughness -
            edited_material.roughness) > 0.0001f)
    {
        goto cleanup;
    }

    /* Redo Revert -> source state is restored again. */
    if (sandbox3d_game_authoring_redo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            placed_child,
            &child_id,
            &object) != HENKA_SUCCESS ||
        object.source.prefab_local_transform_override ||
        object.renderer.material_override ||
        henka_scene_get_entity_local_transform(
            scene, placed_child, &observed_local) != HENKA_SUCCESS ||
        fabsf(observed_local.position.x - source_local.position.x) > 0.0001f ||
        henka_scene_get_entity_material_asset_state(
            scene,
            placed_child,
            &material_revision,
            &material_overridden) != HENKA_SUCCESS ||
        material_overridden)
    {
        goto cleanup;
    }

    /* Undo Revert, then Undo Apply -> return to the pre-Apply source state. */
    if (sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            placed_child,
            &child_id,
            &object) != HENKA_SUCCESS ||
        object.source.prefab_local_transform_override ||
        object.renderer.material_override ||
        henka_scene_get_entity_local_transform(
            scene, placed_child, &observed_local) != HENKA_SUCCESS ||
        fabsf(observed_local.position.x - source_local.position.x) > 0.0001f ||
        fabsf(observed_local.position.y - source_local.position.y) > 0.0001f ||
        fabsf(observed_local.position.z - source_local.position.z) > 0.0001f ||
        !sandbox3d_game_authoring_can_redo(authoring))
    {
        goto cleanup;
    }

    /* Redo Apply -> explicit instance override is restored deterministically. */
    if (sandbox3d_game_authoring_redo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            placed_child,
            &child_id,
            &object) != HENKA_SUCCESS ||
        !object.source.prefab_local_transform_override ||
        !object.renderer.material_override ||
        henka_scene_get_entity_local_transform(
            scene, placed_child, &observed_local) != HENKA_SUCCESS ||
        fabsf(observed_local.position.x - edited_local.position.x) > 0.0001f ||
        fabsf(observed_local.position.y - edited_local.position.y) > 0.0001f ||
        fabsf(observed_local.position.z - edited_local.position.z) > 0.0001f)
    {
        goto cleanup;
    }

    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(source_scene);
    henka_engine_destroy(engine);
    (void)remove("build/test_tmp/henka.project");
    (void)remove("build/test_tmp/prefab_apply_revert_history.hscene");
    (void)remove("build/test_tmp/prefab_apply_revert_history.hprefab");
    (void)remove(vertex_shader_path);
    (void)remove(fragment_shader_path);
    (void)remove(material_gltf_path);
    return success;
}
static void test_write_u16(unsigned char* bytes, size_t offset, uint16_t value)
{
    bytes[offset] = (unsigned char)(value & 0xffU);
    bytes[offset + 1U] = (unsigned char)((value >> 8U) & 0xffU);
}

static void test_write_u32(unsigned char* bytes, size_t offset, uint32_t value)
{
    bytes[offset] = (unsigned char)(value & 0xffU);
    bytes[offset + 1U] = (unsigned char)((value >> 8U) & 0xffU);
    bytes[offset + 2U] = (unsigned char)((value >> 16U) & 0xffU);
    bytes[offset + 3U] = (unsigned char)((value >> 24U) & 0xffU);
}

static bool test_write_audio_fixture(const char* path)
{
    const size_t frame_count = 128U;
    const size_t data_size = frame_count * sizeof(int16_t);
    const size_t file_size = 44U + data_size;
    unsigned char* bytes = (unsigned char*)calloc(1U, file_size);
    FILE* file = NULL;
    size_t frame_index;
    bool success;
    if (bytes == NULL)
    {
        return false;
    }
    memcpy(bytes, "RIFF", 4U);
    test_write_u32(bytes, 4U, (uint32_t)(file_size - 8U));
    memcpy(bytes + 8U, "WAVEfmt ", 8U);
    test_write_u32(bytes, 16U, 16U);
    test_write_u16(bytes, 20U, 1U);
    test_write_u16(bytes, 22U, 1U);
    test_write_u32(bytes, 24U, 48000U);
    test_write_u32(bytes, 28U, 48000U * sizeof(int16_t));
    test_write_u16(bytes, 32U, sizeof(int16_t));
    test_write_u16(bytes, 34U, 16U);
    memcpy(bytes + 36U, "data", 4U);
    test_write_u32(bytes, 40U, (uint32_t)data_size);
    for (frame_index = 0U; frame_index < frame_count; ++frame_index)
    {
        const int16_t sample = (frame_index % 2U) == 0U ? INT16_MAX / 4 : INT16_MIN / 4;
        test_write_u16(bytes, 44U + frame_index * sizeof(int16_t), (uint16_t)sample);
    }
#if defined(_MSC_VER)
    (void)fopen_s(&file, path, "wb");
#else
    file = fopen(path, "wb");
#endif
    success = file != NULL && fwrite(bytes, 1U, file_size, file) == file_size;
    if (file != NULL && fclose(file) != 0)
    {
        success = false;
    }
    free(bytes);
    return success;
}

/* The palette creates a real source-less, non-rendering authoring point.
 * Prove its ownership/failure path, cold materialization and actual Play
 * mixer output through the same coordinator the editor invokes. */
static bool test_native_audio_emitter_creation(void)
{
    const size_t baseline = henka_memory_get_allocation_count();
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_scene* cold_scene = NULL;
    sandbox3d_game_authoring* cold = NULL;
    henka_audio_system* mixer = NULL;
    henka_scene_document_object object;
    henka_scene_document_id id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id read_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity entity = HENKA_INVALID_ENTITY, cold_entity = HENKA_INVALID_ENTITY;
    henka_mesh* mesh = NULL;
    henka_transform transform = henka_transform_identity();
    henka_transform restored_transform;
    char root[96], scene_path[128], clip_path[128], manifest_path[128];
    size_t failures = 0U;
    bool reached_success = false, success = false, root_owned = false;
    float samples[128] = {0};
    float magnitude = 0.0f;
#define AUDIO_POINT_CHECK(predicate) do { if (!(predicate)) { \
    fprintf(stderr, "audio point assertion failed: %s (line %d)\n", #predicate, __LINE__); goto done; } } while (0)
    transform.position = (henka_vec3){0.25f, 1.0f, -0.5f};
    /* Isolated allocator budgets prevent prior successful reservations from
     * masking a failing creation boundary. */
    for (size_t budget = 0U; budget < 128U; ++budget)
    {
        AUDIO_POINT_CHECK(henka_scene_create(&scene) == HENKA_SUCCESS);
        AUDIO_POINT_CHECK(sandbox3d_game_authoring_create(scene, "", &authoring) == HENKA_SUCCESS);
        henka_memory_test_fail_after(budget);
        const henka_result result = sandbox3d_game_authoring_create_audio_emitter(
            authoring, transform, &entity, &id);
        henka_memory_test_disable_failures();
        if (result == HENKA_SUCCESS)
        {
            AUDIO_POINT_CHECK(henka_scene_get_entity_count(scene) == 1U &&
                sandbox3d_game_authoring_get_object_count(authoring) == 1U);
            reached_success = true;
        }
        else
        {
            AUDIO_POINT_CHECK(entity == HENKA_INVALID_ENTITY &&
                id == HENKA_INVALID_SCENE_DOCUMENT_ID &&
                henka_scene_get_entity_count(scene) == 0U &&
                sandbox3d_game_authoring_get_object_count(authoring) == 0U);
            ++failures;
        }
        sandbox3d_game_authoring_destroy(authoring); authoring = NULL;
        henka_scene_destroy(scene); scene = NULL;
        AUDIO_POINT_CHECK(henka_memory_get_allocation_count() == baseline);
        if (reached_success) break;
    }
    AUDIO_POINT_CHECK(reached_success && failures > 0U);
    (void)snprintf(root,sizeof(root),"native_audio_point_%d",(int)sandbox3d_test_process_id());
    (void)snprintf(scene_path,sizeof(scene_path),"%s/audio_point.hscene",root);
    (void)snprintf(clip_path,sizeof(clip_path),"%s/point.wav",root);
    (void)snprintf(manifest_path,sizeof(manifest_path),"%s/henka.project",root);
    AUDIO_POINT_CHECK(sandbox3d_test_make_directory(root) == 0);
    root_owned = true;
    AUDIO_POINT_CHECK(henka_scene_create(&scene) == HENKA_SUCCESS);
    const henka_camera camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 16.0f / 9.0f, 0.1f, 100.0f);
    AUDIO_POINT_CHECK(henka_scene_set_camera(scene,&camera) == HENKA_SUCCESS);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_create(scene,"audio_point.hscene",&authoring) == HENKA_SUCCESS);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_create_audio_emitter(authoring,transform,&entity,&id) == HENKA_SUCCESS);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_get_object_for_entity(authoring,entity,&read_id,&object) == HENKA_SUCCESS);
    AUDIO_POINT_CHECK(id == read_id && id != HENKA_INVALID_SCENE_DOCUMENT_ID &&
        strcmp(object.name,"Audio Emitter")==0 && object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_NONE &&
        !object.renderer.enabled && object.visible && !object.physics.enabled && !object.interaction.enabled &&
        !object.audio.enabled && object.audio.clip_path[0]=='\0' && object.audio.spatial &&
        henka_scene_get_entity_mesh(scene,entity,&mesh)==HENKA_SUCCESS && mesh==NULL);
    AUDIO_POINT_CHECK(test_write_audio_fixture(clip_path));
    object.audio.enabled=true; object.audio.looping=true; object.audio.gain=0.5f;
    (void)snprintf(object.audio.clip_path,sizeof(object.audio.clip_path),"point.wav");
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_update_object_for_entity(authoring,entity,&object)==HENKA_SUCCESS);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(authoring); authoring=NULL;
    henka_scene_destroy(scene); scene=NULL;
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_open_scene(root,"audio_point.hscene",&cold_scene,&cold)==HENKA_SUCCESS);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_get_entity_for_document_id(cold,id,&cold_entity)==HENKA_SUCCESS);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_get_object_for_entity(cold,cold_entity,&read_id,&object)==HENKA_SUCCESS);
    AUDIO_POINT_CHECK(read_id==id && object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_NONE && !object.renderer.enabled &&
        object.audio.enabled && object.audio.looping && object.audio.spatial && object.audio.gain==0.5f &&
        strcmp(object.audio.clip_path,"point.wav")==0 && !object.physics.enabled &&
        henka_scene_get_entity_world_transform(cold_scene,cold_entity,&restored_transform)==HENKA_SUCCESS &&
        restored_transform.position.x==transform.position.x && restored_transform.position.y==transform.position.y &&
        restored_transform.position.z==transform.position.z);
    AUDIO_POINT_CHECK(henka_audio_system_create(&(henka_audio_system_config){0U},&mixer)==HENKA_SUCCESS);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_set_audio_system(cold,mixer)==HENKA_SUCCESS);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_start_play(cold)==HENKA_SUCCESS);
    AUDIO_POINT_CHECK(henka_audio_system_get_active_voice_count(mixer)==1U);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_create_audio_emitter(cold,transform,&entity,&read_id)==HENKA_ERROR_INVALID_STATE &&
        entity==HENKA_INVALID_ENTITY && read_id==HENKA_INVALID_SCENE_DOCUMENT_ID);
    AUDIO_POINT_CHECK(henka_audio_system_mix(mixer,samples,64U)==HENKA_SUCCESS);
    for (size_t i=0U;i<sizeof(samples)/sizeof(samples[0]);++i) magnitude+=fabsf(samples[i]);
    AUDIO_POINT_CHECK(magnitude>0.01f);
    AUDIO_POINT_CHECK(sandbox3d_game_authoring_stop_play(cold)==HENKA_SUCCESS &&
        henka_audio_system_get_active_voice_count(mixer)==0U &&
        sandbox3d_game_authoring_set_audio_system(cold,NULL)==HENKA_SUCCESS);
    printf("NATIVE_AUDIO_POINT rollback_failures=%zu cold_document=%llu mixed_abs_sum=%.6f\n",failures,(unsigned long long)id,(double)magnitude);
    success=true;
done:
    henka_memory_test_disable_failures();
    sandbox3d_game_authoring_destroy(cold); henka_scene_destroy(cold_scene);
    sandbox3d_game_authoring_destroy(authoring); henka_scene_destroy(scene);
    henka_audio_system_destroy(mixer);
    if(root_owned)
    {
        (void)remove(scene_path);(void)remove(clip_path);(void)remove(manifest_path);
        (void)sandbox3d_test_remove_directory(root);
    }
    return success && henka_memory_get_allocation_count()==baseline;
#undef AUDIO_POINT_CHECK
}

static bool test_inline_material_capture_is_complete(void)
{
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_material material = henka_material_default();
    henka_scene_document_object object;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id captured_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    bool success = false;

    material.shader = (henka_shader*)(uintptr_t)1U;
    material.type = HENKA_MATERIAL_TYPE_UNLIT;
    material.base_color_uv_set = 1;
    material.normal_uv_set = 1;
    material.metallic_roughness_uv_set = 1;
    material.occlusion_uv_set = 1;
    material.emissive_uv_set = 1;
    material.transmission_uv_set = 1;
    material.thickness_uv_set = 1;
    material.base_color = (henka_vec4){0.12f, 0.23f, 0.34f, 0.45f};
    material.metallic = 0.56f;
    material.roughness = 0.67f;
    material.specular_factor = 0.78f;
    material.specular_color = (henka_vec3){0.21f, 0.32f, 0.43f};
    material.ior = 1.31f;
    material.transmission = 0.24f;
    material.thickness = 0.73f;
    material.attenuation_distance = 12.5f;
    material.attenuation_color = (henka_vec3){0.41f, 0.52f, 0.63f};
    material.subsurface = 0.17f;
    material.subsurface_color = (henka_vec3){0.64f, 0.35f, 0.26f};
    material.normal_scale = 0.83f;
    material.occlusion_strength = 0.74f;
    material.emissive_color = (henka_vec3){0.11f, 0.22f, 0.33f};
    material.emissive_strength = 1.25f;
    material.clearcoat = 0.36f;
    material.clearcoat_roughness = 0.29f;
    material.alpha_cutoff = 0.41f;
    material.alpha_mode = HENKA_MATERIAL_ALPHA_BLENDED;
    material.use_texture = false;
    material.use_lighting = false;
    material.depth_test = false;
    material.double_sided = true;
    material.cast_shadows = false;
    material.receive_shadows = false;
    material.sheen_color = (henka_vec3){0.18f, 0.27f, 0.39f};
    material.sheen_roughness = 0.48f;

    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(scene, "Inline Material")) ==
            HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_material(scene, entity, material) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            scene,
            "build/test_tmp/inline_material_capture.hscene",
            &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &object_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &captured_id, &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    success = captured_id == object_id && object.renderer.material_override &&
        object.renderer.material_type == material.type &&
        object.renderer.base_color_uv_set == material.base_color_uv_set &&
        object.renderer.normal_uv_set == material.normal_uv_set &&
        object.renderer.metallic_roughness_uv_set == material.metallic_roughness_uv_set &&
        object.renderer.occlusion_uv_set == material.occlusion_uv_set &&
        object.renderer.emissive_uv_set == material.emissive_uv_set &&
        object.renderer.transmission_uv_set == material.transmission_uv_set &&
        object.renderer.thickness_uv_set == material.thickness_uv_set &&
        object.renderer.specular_factor == material.specular_factor &&
        object.renderer.specular_color.x == material.specular_color.x &&
        object.renderer.specular_color.y == material.specular_color.y &&
        object.renderer.specular_color.z == material.specular_color.z &&
        object.renderer.ior == material.ior &&
        object.renderer.transmission == material.transmission &&
        object.renderer.thickness == material.thickness &&
        object.renderer.attenuation_distance == material.attenuation_distance &&
        object.renderer.attenuation_color.x == material.attenuation_color.x &&
        object.renderer.attenuation_color.y == material.attenuation_color.y &&
        object.renderer.attenuation_color.z == material.attenuation_color.z &&
        object.renderer.subsurface == material.subsurface &&
        object.renderer.subsurface_color.x == material.subsurface_color.x &&
        object.renderer.subsurface_color.y == material.subsurface_color.y &&
        object.renderer.subsurface_color.z == material.subsurface_color.z &&
        object.renderer.normal_scale == material.normal_scale &&
        object.renderer.occlusion_strength == material.occlusion_strength &&
        object.renderer.clearcoat == material.clearcoat &&
        object.renderer.clearcoat_roughness == material.clearcoat_roughness &&
        object.renderer.alpha_cutoff == material.alpha_cutoff &&
        object.renderer.alpha_mode == material.alpha_mode &&
        object.renderer.use_texture == material.use_texture &&
        object.renderer.use_lighting == material.use_lighting &&
        object.renderer.depth_test == material.depth_test &&
        object.renderer.double_sided == material.double_sided &&
        object.renderer.cast_shadows == material.cast_shadows &&
        object.renderer.receive_shadows == material.receive_shadows &&
        object.renderer.sheen_color.x == material.sheen_color.x &&
        object.renderer.sheen_color.y == material.sheen_color.y &&
        object.renderer.sheen_color.z == material.sheen_color.z &&
        object.renderer.sheen_roughness == material.sheen_roughness;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove("build/test_tmp/inline_material_capture.hscene");
    return success;
}

static bool test_renderer_enablement_capture_is_complete(void)
{
    const char* relative_path =
        "build/test_tmp/renderer_enablement_capture.hscene";
    henka_camera camera;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_scene_document_object object;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_object_info info;
    henka_entity entity = HENKA_INVALID_ENTITY;
    bool success = false;

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        16.0f / 9.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
             scene,
             "Renderer Enablement")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_renderer_enabled(scene, entity, false) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            scene,
            relative_path,
            &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring,
            entity,
            &object_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            entity,
            &object_id,
            &object) != HENKA_SUCCESS ||
        henka_scene_get_entity_info(scene, entity, &info) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    success = object.renderer.enabled == info.renderer_enabled &&
        !object.renderer.enabled;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove(relative_path);
    return success;
}

static bool test_scene_environment_save_load_is_complete(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "renderer_environment_persistence.hscene";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_camera camera;
    henka_scene_environment_desc expected = henka_scene_environment_default();
    henka_scene_environment_desc changed = henka_scene_environment_default();
    henka_scene_environment_desc actual;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    bool success = false;

    expected.ground_color = (henka_vec3){0.07f, 0.11f, 0.16f};
    expected.horizon_color = (henka_vec3){0.31f, 0.24f, 0.19f};
    expected.zenith_color = (henka_vec3){0.02f, 0.04f, 0.09f};
    expected.intensity = 2.35f;
    expected.hdr_rotation = 0.63f;
    expected.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    expected.atmosphere.rayleigh_scattering = 1.4f;
    expected.atmosphere.mie_scattering = 0.12f;
    expected.atmosphere.mie_anisotropy = 0.35f;
    expected.atmosphere.density = 1.3f;
    expected.atmosphere.turbidity = 3.4f;
    expected.atmosphere.ozone_absorption = 0.7f;
    expected.atmosphere.atmosphere_height = 83000.0f;
    expected.atmosphere.planet_radius = 6380000.0f;
    expected.atmosphere.ground_albedo = (henka_vec3){0.22f, 0.27f, 0.19f};
    expected.atmosphere.horizon_intensity = 1.7f;
    expected.sun.enabled = true;
    expected.sun.manual_direction = true;
    expected.sun.direction = (henka_vec3){-0.35f, -0.91f, -0.22f};
    expected.sun.color = (henka_vec3){1.0f, 0.77f, 0.55f};
    expected.sun.intensity = 3.6f;
    expected.sun.angular_radius = 0.012f;
    expected.moon.enabled = true;
    expected.moon.manual_direction = true;
    expected.moon.direction = (henka_vec3){0.21f, -0.74f, 0.42f};
    expected.moon.color = (henka_vec3){0.42f, 0.55f, 0.86f};
    expected.moon.intensity = 0.28f;
    expected.moon.angular_radius = 0.008f;
    expected.stars.enabled = true;
    expected.stars.intensity = 0.19f;
    expected.stars.rotation = 1.2f;
    expected.time_of_day_hours = 19.5f;
    expected.day_length_seconds = 420.0f;
    expected.time_scale = 1.75f;
    expected.time_of_day_enabled = true;
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        16.0f / 9.0f,
        0.1f,
        100.0f);

    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_environment(scene, expected) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
             scene,
             "Renderer Environment")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            scene,
            relative_path,
            &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring,
            entity,
            &object_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        henka_scene_set_environment(scene, changed) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(authoring, project_root) != HENKA_SUCCESS ||
        henka_scene_get_environment(scene, &actual) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    success = actual.hdr_texture == NULL &&
        actual.ground_color.x == expected.ground_color.x &&
        actual.ground_color.y == expected.ground_color.y &&
        actual.ground_color.z == expected.ground_color.z &&
        actual.horizon_color.x == expected.horizon_color.x &&
        actual.horizon_color.y == expected.horizon_color.y &&
        actual.horizon_color.z == expected.horizon_color.z &&
        actual.zenith_color.x == expected.zenith_color.x &&
        actual.zenith_color.y == expected.zenith_color.y &&
        actual.zenith_color.z == expected.zenith_color.z &&
        actual.intensity == expected.intensity &&
        actual.hdr_rotation == expected.hdr_rotation &&
        actual.mode == expected.mode &&
        actual.atmosphere.rayleigh_scattering == expected.atmosphere.rayleigh_scattering &&
        actual.atmosphere.mie_scattering == expected.atmosphere.mie_scattering &&
        actual.atmosphere.mie_anisotropy == expected.atmosphere.mie_anisotropy &&
        actual.atmosphere.density == expected.atmosphere.density &&
        actual.atmosphere.turbidity == expected.atmosphere.turbidity &&
        actual.atmosphere.ozone_absorption == expected.atmosphere.ozone_absorption &&
        actual.atmosphere.atmosphere_height == expected.atmosphere.atmosphere_height &&
        actual.atmosphere.planet_radius == expected.atmosphere.planet_radius &&
        actual.atmosphere.ground_albedo.x == expected.atmosphere.ground_albedo.x &&
        actual.atmosphere.ground_albedo.y == expected.atmosphere.ground_albedo.y &&
        actual.atmosphere.ground_albedo.z == expected.atmosphere.ground_albedo.z &&
        actual.atmosphere.horizon_intensity == expected.atmosphere.horizon_intensity &&
        actual.sun.enabled == expected.sun.enabled &&
        actual.sun.manual_direction == expected.sun.manual_direction &&
        actual.sun.direction.x == expected.sun.direction.x &&
        actual.sun.direction.y == expected.sun.direction.y &&
        actual.sun.direction.z == expected.sun.direction.z &&
        actual.sun.color.x == expected.sun.color.x &&
        actual.sun.color.y == expected.sun.color.y &&
        actual.sun.color.z == expected.sun.color.z &&
        actual.sun.intensity == expected.sun.intensity &&
        actual.sun.angular_radius == expected.sun.angular_radius &&
        actual.moon.enabled == expected.moon.enabled &&
        actual.moon.manual_direction == expected.moon.manual_direction &&
        actual.moon.direction.x == expected.moon.direction.x &&
        actual.moon.direction.y == expected.moon.direction.y &&
        actual.moon.direction.z == expected.moon.direction.z &&
        actual.moon.color.x == expected.moon.color.x &&
        actual.moon.color.y == expected.moon.color.y &&
        actual.moon.color.z == expected.moon.color.z &&
        actual.moon.intensity == expected.moon.intensity &&
        actual.moon.angular_radius == expected.moon.angular_radius &&
        actual.stars.enabled == expected.stars.enabled &&
        actual.stars.intensity == expected.stars.intensity &&
        actual.stars.rotation == expected.stars.rotation &&
        actual.time_of_day_hours == expected.time_of_day_hours &&
        actual.day_length_seconds == expected.day_length_seconds &&
        actual.time_scale == expected.time_scale &&
        actual.time_of_day_enabled == expected.time_of_day_enabled;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove("build/test_tmp/henka.project");
    (void)remove("build/test_tmp/renderer_environment_persistence.hscene");
    return success;
}

static bool test_scene_render_settings_save_load_is_complete(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "renderer_settings_persistence.hscene";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_camera camera;
    henka_scene_render_settings expected = henka_scene_render_settings_default();
    henka_scene_render_settings changed = henka_scene_render_settings_default();
    henka_scene_render_settings actual;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    bool success = false;

    expected.light_direction = (henka_vec3){-0.31f, -0.88f, -0.21f};
    expected.light_color = (henka_vec3){0.83f, 0.67f, 0.51f};
    expected.light_intensity = 4.25f;
    expected.ambient_color = (henka_vec3){0.24f, 0.29f, 0.37f};
    expected.fog = (henka_scene_fog_desc){
        true,
        HENKA_SCENE_FOG_EXPONENTIAL_SQUARED,
        (henka_vec3){0.09f, 0.14f, 0.21f},
        6.0f,
        96.0f,
        0.035f};
    if (henka_scene_render_settings_validate(&expected) != HENKA_SUCCESS)
    {
        return false;
    }
    expected.light_direction = henka_vec3_normalize(expected.light_direction);
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        16.0f / 9.0f,
        0.1f,
        100.0f);

    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_render_settings(scene, expected) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
             scene,
             "Renderer Settings")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            scene,
            relative_path,
            &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring,
            entity,
            &object_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        henka_scene_set_render_settings(scene, changed) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(authoring, project_root) != HENKA_SUCCESS ||
        henka_scene_get_render_settings(scene, &actual) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    success = actual.light_direction.x == expected.light_direction.x &&
        actual.light_direction.y == expected.light_direction.y &&
        actual.light_direction.z == expected.light_direction.z &&
        actual.light_color.x == expected.light_color.x &&
        actual.light_color.y == expected.light_color.y &&
        actual.light_color.z == expected.light_color.z &&
        actual.light_intensity == expected.light_intensity &&
        actual.ambient_color.x == expected.ambient_color.x &&
        actual.ambient_color.y == expected.ambient_color.y &&
        actual.ambient_color.z == expected.ambient_color.z &&
        actual.fog.enabled == expected.fog.enabled &&
        actual.fog.mode == expected.fog.mode &&
        actual.fog.color.x == expected.fog.color.x &&
        actual.fog.color.y == expected.fog.color.y &&
        actual.fog.color.z == expected.fog.color.z &&
        actual.fog.start_distance == expected.fog.start_distance &&
        actual.fog.end_distance == expected.fog.end_distance &&
        actual.fog.density == expected.fog.density;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove("build/test_tmp/henka.project");
    (void)remove("build/test_tmp/renderer_settings_persistence.hscene");
    return success;
}

static bool test_scene_render_resources_save_load_is_complete(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "renderer_resources_persistence.hscene";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_camera camera;
    henka_scene_render_resources expected = henka_scene_render_resources_default();
    henka_scene_render_resources changed = henka_scene_render_resources_default();
    henka_scene_render_resources actual;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    bool success = false;

    expected.local_light_active[1] = true;
    expected.local_lights[1] = (henka_scene_light_desc){
        HENKA_SCENE_LIGHT_POINT,
        {2.0f, 3.0f, 4.0f},
        {0.0f, -1.0f, 0.0f},
        {0.7f, 0.8f, 1.0f},
        18.0f,
        16.0f,
        0.0f,
        0.0f,
        true, {0}};
    expected.local_light_active[2]=true;
    expected.local_lights[2]=expected.local_lights[1];
    expected.local_lights[2].type=HENKA_SCENE_LIGHT_SPOT;
    expected.local_lights[2].inner_cone_cosine=.94f;
    expected.local_lights[2].outer_cone_cosine=.85f;
    expected.local_lights[2].upper_cutoff=(henka_scene_spot_cutoff){true,{0,0,1},-.03f,.01f};
    expected.reflection_probe_active[3] = true;
    expected.reflection_probes[3] = (henka_scene_reflection_probe_desc){
        {-1.0f, 2.0f, -3.0f},
        {5.0f, 4.0f, 6.0f},
        0.75f,
        true,
        false};
    if (henka_scene_render_resources_validate(&expected) != HENKA_SUCCESS)
    {
        return false;
    }
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        16.0f / 9.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_scene_set_render_resources(scene, expected) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    henka_scene_light_entry extended[2]={{4,expected.local_lights[2]},{9,expected.local_lights[2]}};
    extended[1].light.intensity=73.0f;extended[1].light.enabled=false;
    if(henka_scene_set_extended_lights(scene,extended,2)!=HENKA_SUCCESS)goto cleanup;
    if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    entity = henka_scene_create_entity_named(scene, "Renderer Resources");
    if (entity == HENKA_INVALID_ENTITY)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_create(scene, relative_path, &authoring) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_register_entity(authoring, entity, &object_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_result save_result = sandbox3d_game_authoring_save(authoring, project_root);
        if (save_result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_scene_set_render_resources(scene, changed) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if(henka_scene_set_extended_lights(scene,NULL,0)!=HENKA_SUCCESS)goto cleanup;
    if (sandbox3d_game_authoring_load(authoring, project_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_scene_get_render_resources(scene, &actual) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    const henka_scene_light_entry* restored=NULL;size_t restored_count=0;
    if(henka_scene_get_extended_lights(scene,&restored,&restored_count)!=HENKA_SUCCESS ||
        restored_count!=2 || restored[0].index!=4 || restored[1].index!=9 ||
        restored[1].light.intensity!=73.0f||restored[1].light.enabled||
        !restored[0].light.upper_cutoff.enabled||!restored[1].light.upper_cutoff.enabled||
        restored[0].light.upper_cutoff.fade_start_radians!=-.03f||
        restored[1].light.upper_cutoff.fade_end_radians!=.01f)goto cleanup;
    success = actual.local_light_active[1] &&
        actual.local_lights[1].type == HENKA_SCENE_LIGHT_POINT &&
        actual.local_lights[1].position.x == expected.local_lights[1].position.x &&
        actual.local_lights[1].intensity == expected.local_lights[1].intensity &&
        actual.local_light_active[2]&&actual.local_lights[2].upper_cutoff.enabled&&
        actual.local_lights[2].upper_cutoff.up.z==1.0f&&
        actual.local_lights[2].upper_cutoff.fade_start_radians==-.03f&&
        actual.local_lights[2].upper_cutoff.fade_end_radians==.01f&&
        !actual.local_light_active[0] &&
        actual.reflection_probe_active[3] &&
        actual.reflection_probes[3].position.z == expected.reflection_probes[3].position.z &&
        actual.reflection_probes[3].influence == expected.reflection_probes[3].influence &&
        !actual.reflection_probes[3].box_projection;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove("build/test_tmp/henka.project");
    (void)remove("build/test_tmp/renderer_resources_persistence.hscene");
    return success;
}

static bool test_material_asset_capture_authority_boundary(void)
{
    const henka_material_asset* asset =
        (const henka_material_asset*)(uintptr_t)1U;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_scene_document_object object;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_material material = henka_material_default();
    bool success = false;

    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
             scene, "Manager Material")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_material_asset(scene, entity, asset) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            scene,
            "build/test_tmp/asset_material_capture.hscene",
            &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &object_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        object_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &object_id, &object) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        object_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        goto cleanup;
    }

    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove("build/test_tmp/asset_material_capture.hscene");
    if (!success)
    {
        return false;
    }

    scene = NULL;
    authoring = NULL;
    entity = HENKA_INVALID_ENTITY;
    object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    material.shader = (henka_shader*)(uintptr_t)1U;
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
             scene, "Overridden Material")) == HENKA_INVALID_ENTITY ||
        henka_scene_apply_material_asset_override(
            scene, entity, asset, material) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            scene,
            "build/test_tmp/asset_material_override_capture.hscene",
            &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &object_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        object_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &object_id, &object) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        object_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        success = false;
    }
    else
    {
        success = true;
    }
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove("build/test_tmp/asset_material_override_capture.hscene");
    if (!success)
    {
        return false;
    }

    scene = NULL;
    authoring = NULL;
    entity = HENKA_INVALID_ENTITY;
    object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    material = henka_material_default();
    material.shader = (henka_shader*)(uintptr_t)1U;
    material.terrain_layers_enabled = true;
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
             scene, "Standalone Texture")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_material(scene, entity, material) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            scene,
            "build/test_tmp/standalone_texture_capture.hscene",
            &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &object_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        object_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &object_id, &object) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        object_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        success = false;
    }
    else
    {
        success = true;
    }
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove("build/test_tmp/standalone_texture_capture.hscene");
    return success;
}

static bool test_update_object_failure_is_transactional(void)
{
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity parent = HENKA_INVALID_ENTITY;
    henka_entity child = HENKA_INVALID_ENTITY;
    henka_scene_document_id parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object before;
    henka_scene_document_object candidate;
    henka_scene_document_object after;
    henka_transform before_transform;
    henka_transform after_transform;
    henka_entity before_parent = HENKA_INVALID_ENTITY;
    henka_entity after_parent = HENKA_INVALID_ENTITY;
    henka_result result;
    bool success = false;

    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            scene,
            "build/test_tmp/game_authoring_transaction.hscene",
            &authoring) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    parent = henka_scene_create_entity_named(scene, "Transactional Parent");
    child = henka_scene_create_entity_named(scene, "Transactional Child");
    if (parent == HENKA_INVALID_ENTITY || child == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(
            authoring, parent, &parent_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, child, &child_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &child_id, &before) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, child, &before_transform) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(scene, child, &before_parent) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    candidate = before;
    candidate.transform.position.x += 3.0f;
    candidate.parent_id = parent_id;
    scene->render_revision = UINT64_MAX - UINT64_C(1);
    scene->content_revision = UINT64_MAX - UINT64_C(1);
    result = sandbox3d_game_authoring_update_object_for_entity(
        authoring, child, &candidate);
    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &child_id, &after) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, child, &after_transform) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(scene, child, &after_parent) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    success = result == HENKA_ERROR_LIMIT &&
        after.parent_id == before.parent_id &&
        after.transform.position.x == before.transform.position.x &&
        after_transform.position.x == before_transform.position.x &&
        after_parent == before_parent &&
        scene->render_revision == UINT64_MAX - UINT64_C(1) &&
        scene->content_revision == UINT64_MAX - UINT64_C(1);

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    return success;
}

static bool test_load_failure_is_transactional(void)
{
    const char* relative_path =
        "build/test_tmp/game_authoring_load_transaction.hscene";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_scene_document* candidate_document = NULL;
    henka_camera camera;
    henka_scene_document_object parent_object;
    henka_scene_document_object child_object;
    henka_scene_document_object loaded_parent;
    henka_scene_document_object loaded_child;
    henka_entity parent = HENKA_INVALID_ENTITY;
    henka_entity child = HENKA_INVALID_ENTITY;
    henka_entity parent_before = HENKA_INVALID_ENTITY;
    henka_entity parent_after = HENKA_INVALID_ENTITY;
    henka_scene_document_id parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id candidate_parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id candidate_child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_transform parent_transform_before;
    henka_transform parent_transform_after;
    henka_result result;
    bool success = false;

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        16.0f / 9.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(scene, relative_path, &authoring) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    parent = henka_scene_create_entity_named(scene, "Load Transaction Parent");
    child = henka_scene_create_entity_named(scene, "Load Transaction Child");
    if (parent == HENKA_INVALID_ENTITY || child == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(
            authoring, parent, &parent_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, child, &child_id) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(scene, child, &parent_before) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, parent, &parent_transform_before) != HENKA_SUCCESS ||
        henka_scene_document_create(&candidate_document) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    parent_object = henka_scene_document_object_default();
    child_object = henka_scene_document_object_default();
    if (henka_scene_document_add_object(
            candidate_document, &parent_object, &candidate_parent_id) != HENKA_SUCCESS ||
        henka_scene_document_add_object(
            candidate_document, &child_object, &candidate_child_id) != HENKA_SUCCESS ||
        candidate_parent_id != parent_id || candidate_child_id != child_id)
    {
        goto cleanup;
    }
    if (henka_scene_document_get_object(
            candidate_document, candidate_parent_id, &parent_object) != HENKA_SUCCESS ||
        henka_scene_document_get_object(
            candidate_document, candidate_child_id, &child_object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    parent_object.transform.position.x = 4.0f;
    child_object.parent_id = candidate_parent_id;
    if (henka_scene_document_set_object(
            candidate_document, &parent_object) != HENKA_SUCCESS ||
        henka_scene_document_set_object(
            candidate_document, &child_object) != HENKA_SUCCESS ||
        henka_scene_document_save_file(
            candidate_document, ".", relative_path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    scene->render_revision = UINT64_MAX - UINT64_C(1);
    scene->content_revision = UINT64_MAX - UINT64_C(1);
    result = sandbox3d_game_authoring_load(authoring, ".");
    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring, parent, &parent_id, &loaded_parent) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &child_id, &loaded_child) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(scene, child, &parent_after) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, parent, &parent_transform_after) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    success = result == HENKA_ERROR_LIMIT &&
        loaded_parent.transform.position.x == 0.0f &&
        loaded_child.parent_id == HENKA_INVALID_SCENE_DOCUMENT_ID &&
        parent_after == parent_before &&
        parent_transform_after.position.x == parent_transform_before.position.x &&
        scene->render_revision == UINT64_MAX - UINT64_C(1) &&
        scene->content_revision == UINT64_MAX - UINT64_C(1);
cleanup:
    henka_scene_document_destroy(candidate_document);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove(relative_path);
    return success;
}

static bool test_load_allocation_failure_is_transactional(void)
{
    char relative_path[160];
    int relative_path_length;
    const char* failure_stage = "creating an isolated scene path";
    bool observed_out_of_memory = false;
    bool observed_success = false;
    bool success = true;
    size_t failure_budget;

    relative_path_length = snprintf(
        relative_path,
        sizeof(relative_path),
        "build/test_tmp/game_authoring_load_allocation_transaction_%lu.hscene",
        (unsigned long)sandbox3d_test_process_id());
    if (relative_path_length < 0 ||
        (size_t)relative_path_length >= sizeof(relative_path))
    {
        fprintf(stderr, "could not construct isolated allocation-test scene path\n");
        return false;
    }

    for (failure_budget = 0U; failure_budget < 512U; ++failure_budget)
    {
        henka_scene* scene = NULL;
        sandbox3d_game_authoring* authoring = NULL;
        henka_scene_document* candidate_document = NULL;
        henka_scene_document_object parent_object;
        henka_scene_document_object child_object;
        henka_scene_document_object loaded_parent;
        henka_scene_document_object loaded_child;
        henka_camera camera;
        henka_entity parent = HENKA_INVALID_ENTITY;
        henka_entity child = HENKA_INVALID_ENTITY;
        henka_scene_document_id parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
        henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
        henka_scene_document_id candidate_parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
        henka_scene_document_id candidate_child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
        henka_entity parent_after = HENKA_INVALID_ENTITY;
        henka_transform parent_transform_after;
        henka_interaction_desc parent_interaction_before;
        henka_interaction_desc parent_interaction_after;
        henka_interaction_desc child_interaction_before;
        henka_interaction_desc child_interaction_after;
        uint64_t render_revision_before;
        uint64_t content_revision_before;
        henka_result result;

        failure_stage = "creating the baseline scene and authoring state";
        camera = henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD,
            16.0f / 9.0f,
            0.1f,
            100.0f);
        if (henka_scene_create(&scene) != HENKA_SUCCESS ||
            henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_create(
                scene,
                relative_path,
                &authoring) != HENKA_SUCCESS)
        {
            success = false;
            goto iteration_cleanup;
        }
        failure_stage = "creating and registering the test entities";
        parent = henka_scene_create_entity_named(scene, "Allocation Parent");
        child = henka_scene_create_entity_named(scene, "Allocation Child");
        if (parent == HENKA_INVALID_ENTITY ||
            child == HENKA_INVALID_ENTITY ||
            sandbox3d_game_authoring_register_entity(
                authoring,
                parent,
                &parent_id) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_register_entity(
                authoring,
                child,
                &child_id) != HENKA_SUCCESS ||
            henka_scene_document_create(&candidate_document) != HENKA_SUCCESS)
        {
            success = false;
            goto iteration_cleanup;
        }

        failure_stage = "constructing the serialized candidate document";
        parent_object = henka_scene_document_object_default();
        child_object = henka_scene_document_object_default();
        if (henka_scene_document_add_object(
                candidate_document,
                &parent_object,
                &candidate_parent_id) != HENKA_SUCCESS ||
            henka_scene_document_add_object(
                candidate_document,
                &child_object,
                &candidate_child_id) != HENKA_SUCCESS ||
            candidate_parent_id != parent_id ||
            candidate_child_id != child_id ||
            henka_scene_document_get_object(
                candidate_document,
                candidate_parent_id,
                &parent_object) != HENKA_SUCCESS ||
            henka_scene_document_get_object(
                candidate_document,
                candidate_child_id,
                &child_object) != HENKA_SUCCESS)
        {
            success = false;
            goto iteration_cleanup;
        }

        (void)snprintf(
            parent_object.name,
            sizeof(parent_object.name),
            "%s",
            "Loaded Allocation Parent");
        (void)snprintf(
            child_object.name,
            sizeof(child_object.name),
            "%s",
            "Loaded Allocation Child");
        parent_object.transform.position.x = 4.0f;
        child_object.transform.position.y = 2.0f;
        parent_object.interaction.enabled = true;
        parent_object.interaction.max_distance = 8.0f;
        (void)snprintf(
            parent_object.interaction.prompt,
            sizeof(parent_object.interaction.prompt),
            "%s",
            "Inspect loaded parent");
        child_object.interaction.enabled = true;
        child_object.interaction.max_distance = 6.0f;
        (void)snprintf(
            child_object.interaction.prompt,
            sizeof(child_object.interaction.prompt),
            "%s",
            "Inspect loaded child");
        child_object.parent_id = candidate_parent_id;
        failure_stage = "saving the candidate and capturing baseline state";
        if (henka_scene_document_set_object(
                candidate_document,
                &parent_object) != HENKA_SUCCESS ||
            henka_scene_document_set_object(
                candidate_document,
                &child_object) != HENKA_SUCCESS ||
            henka_scene_document_save_file(
                candidate_document,
                ".",
                relative_path) != HENKA_SUCCESS ||
            henka_scene_get_entity_transform(
                scene,
                parent,
                &parent_transform_after) != HENKA_SUCCESS ||
            henka_scene_get_entity_interaction(
                scene,
                parent,
                &parent_interaction_before) != HENKA_SUCCESS ||
            henka_scene_get_entity_interaction(
                scene,
                child,
                &child_interaction_before) != HENKA_SUCCESS ||
            henka_scene_get_entity_interaction(
                scene,
                parent,
                &parent_interaction_after) != HENKA_SUCCESS ||
            henka_scene_get_entity_interaction(
                scene,
                child,
                &child_interaction_after) != HENKA_SUCCESS)
        {
            success = false;
            goto iteration_cleanup;
        }
        render_revision_before = scene->render_revision;
        content_revision_before = scene->content_revision;

        henka_memory_test_fail_after(failure_budget);
        failure_stage = "loading with the requested allocation-failure budget";
        result = sandbox3d_game_authoring_load(authoring, ".");
        henka_memory_test_disable_failures();

        failure_stage = "checking authoritative state after load";
        if (sandbox3d_game_authoring_get_object_for_entity(
                authoring,
                parent,
                &parent_id,
                &loaded_parent) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_get_object_for_entity(
                authoring,
                child,
                &child_id,
                &loaded_child) != HENKA_SUCCESS ||
            henka_scene_get_entity_parent(
                scene,
                child,
                &parent_after) != HENKA_SUCCESS ||
            henka_scene_get_entity_transform(
                scene,
                parent,
                &parent_transform_after) != HENKA_SUCCESS ||
            henka_scene_get_entity_interaction(
                scene,
                parent,
                &parent_interaction_after) != HENKA_SUCCESS ||
            henka_scene_get_entity_interaction(
                scene,
                child,
                &child_interaction_after) != HENKA_SUCCESS)
        {
            success = false;
            goto iteration_cleanup;
        }

        if (result == HENKA_ERROR_OUT_OF_MEMORY)
        {
            observed_out_of_memory = true;
            failure_stage = "checking state preservation after allocation failure";
            if (strcmp(loaded_parent.name, "Allocation Parent") != 0 ||
                strcmp(loaded_child.name, "Allocation Child") != 0 ||
                strcmp(henka_scene_get_entity_name(scene, parent),
                    "Allocation Parent") != 0 ||
                strcmp(henka_scene_get_entity_name(scene, child),
                    "Allocation Child") != 0 ||
                loaded_parent.transform.position.x != 0.0f ||
                loaded_child.transform.position.y != 0.0f ||
                parent_after != HENKA_INVALID_ENTITY ||
                parent_transform_after.position.x != 0.0f ||
                parent_interaction_after.enabled != parent_interaction_before.enabled ||
                parent_interaction_after.max_distance != parent_interaction_before.max_distance ||
                ((parent_interaction_after.prompt == NULL) !=
                    (parent_interaction_before.prompt == NULL)) ||
                (parent_interaction_after.prompt != NULL &&
                    strcmp(parent_interaction_after.prompt,
                        parent_interaction_before.prompt) != 0) ||
                child_interaction_after.enabled != child_interaction_before.enabled ||
                child_interaction_after.max_distance != child_interaction_before.max_distance ||
                ((child_interaction_after.prompt == NULL) !=
                    (child_interaction_before.prompt == NULL)) ||
                (child_interaction_after.prompt != NULL &&
                    strcmp(child_interaction_after.prompt,
                        child_interaction_before.prompt) != 0) ||
                scene->render_revision != render_revision_before ||
                scene->content_revision != content_revision_before)
            {
                fprintf(
                    stderr,
                    "allocation-failure load mutated state at budget %zu\n",
                    failure_budget);
                success = false;
                goto iteration_cleanup;
            }
        }
        else if (result == HENKA_SUCCESS)
        {
            observed_success = true;
            failure_stage = "checking the successful load result";
            if (strcmp(loaded_parent.name, "Loaded Allocation Parent") != 0 ||
                strcmp(loaded_child.name, "Loaded Allocation Child") != 0 ||
                strcmp(henka_scene_get_entity_name(scene, parent),
                    "Loaded Allocation Parent") != 0 ||
                strcmp(henka_scene_get_entity_name(scene, child),
                    "Loaded Allocation Child") != 0 ||
                parent_after != parent ||
                parent_transform_after.position.x != 4.0f ||
                !parent_interaction_after.enabled ||
                parent_interaction_after.max_distance != 8.0f ||
                strcmp(parent_interaction_after.prompt, "Inspect loaded parent") != 0 ||
                !child_interaction_after.enabled ||
                child_interaction_after.max_distance != 6.0f ||
                strcmp(child_interaction_after.prompt, "Inspect loaded child") != 0)
            {
                fprintf(
                    stderr,
                    "allocation-failure load successful-state mismatch at budget %zu: "
                    "parent_doc_name=%d child_doc_name=%d parent_entity_name=%d "
                    "child_entity_name=%d parent_identity=%d parent_x=%.9g "
                    "parent_interaction=%d child_interaction=%d\n",
                    failure_budget,
                    strcmp(loaded_parent.name, "Loaded Allocation Parent") == 0,
                    strcmp(loaded_child.name, "Loaded Allocation Child") == 0,
                    strcmp(henka_scene_get_entity_name(scene, parent),
                        "Loaded Allocation Parent") == 0,
                    strcmp(henka_scene_get_entity_name(scene, child),
                        "Loaded Allocation Child") == 0,
                    parent_after == parent,
                    parent_transform_after.position.x,
                    parent_interaction_after.enabled &&
                        parent_interaction_after.max_distance == 8.0f &&
                        parent_interaction_after.prompt != NULL &&
                        strcmp(parent_interaction_after.prompt,
                            "Inspect loaded parent") == 0,
                    child_interaction_after.enabled &&
                        child_interaction_after.max_distance == 6.0f &&
                        child_interaction_after.prompt != NULL &&
                        strcmp(child_interaction_after.prompt,
                            "Inspect loaded child") == 0);
                success = false;
            }
        }
        else
        {
            fprintf(
                stderr,
                "allocation-failure load returned unexpected result %d at budget %zu\n",
                (int)result,
                failure_budget);
            success = false;
        }

iteration_cleanup:
        if (!success)
        {
            fprintf(
                stderr,
                "allocation-failure load test failed while %s at budget %zu\n",
                failure_stage,
                failure_budget);
        }
        henka_memory_test_disable_failures();
        henka_scene_document_destroy(candidate_document);
        sandbox3d_game_authoring_destroy(authoring);
        henka_scene_destroy(scene);
        if (!success || observed_success)
        {
            break;
        }
    }

    (void)remove(relative_path);
    if (success && (!observed_out_of_memory || !observed_success))
    {
        fprintf(
            stderr,
            "allocation-failure load coverage incomplete after %zu budgets: "
            "observed_out_of_memory=%d observed_success=%d\n",
            failure_budget,
            observed_out_of_memory,
            observed_success);
    }
    return success && observed_out_of_memory && observed_success;
}

static bool test_scene_name_rename_history_and_project_reopen(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "game_authoring_scene_name_history.hscene";
    const char* scene_file =
        "build/test_tmp/game_authoring_scene_name_history.hscene";
    const char* manifest_file = "build/test_tmp/henka.project";
    henka_scene* scene = NULL;
    henka_scene* reopened_scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    sandbox3d_game_authoring* reopened_authoring = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_entity reopened_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id reopened_document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object reopened_object;
    char observed_name[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    char oversized_name[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES + 8U];
    bool success = false;

    (void)remove(scene_file);
    (void)remove(manifest_file);
    memset(oversized_name, 'x', sizeof(oversized_name));
    oversized_name[sizeof(oversized_name) - 1U] = '\0';

    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
            scene, "Scene Rename Identity")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            scene, relative_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_get_scene_name(
            authoring, observed_name, sizeof(observed_name)) != HENKA_SUCCESS ||
        strcmp(observed_name, "Untitled Scene") != 0 ||
        sandbox3d_game_authoring_set_scene_name(
            authoring, "Untitled Scene") != HENKA_SUCCESS ||
        sandbox3d_game_authoring_can_undo(authoring) ||
        sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_set_scene_name(authoring, "") !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_set_scene_name(authoring, oversized_name) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_set_scene_name(authoring, "bad\nname") !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_can_undo(authoring) ||
        sandbox3d_game_authoring_set_scene_name(
            authoring, "Workshop Draft") != HENKA_SUCCESS ||
        sandbox3d_game_authoring_set_scene_name(
            authoring, "Workshop Draft") != HENKA_SUCCESS ||
        !sandbox3d_game_authoring_can_undo(authoring) ||
        sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_scene_name(
            authoring, observed_name, sizeof(observed_name)) != HENKA_SUCCESS ||
        strcmp(observed_name, "Untitled Scene") != 0 ||
        sandbox3d_game_authoring_can_undo(authoring) ||
        !sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_redo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_scene_name(
            authoring, observed_name, sizeof(observed_name)) != HENKA_SUCCESS ||
        strcmp(observed_name, "Workshop Draft") != 0 ||
        sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_set_scene_name(
            authoring, "Scene Rename Persisted") != HENKA_SUCCESS ||
        sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_set_scene_name(
            authoring, "still\tinvalid") != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_get_scene_name(
            authoring, observed_name, sizeof(observed_name)) != HENKA_SUCCESS ||
        strcmp(observed_name, "Scene Rename Persisted") != 0 ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    sandbox3d_game_authoring_destroy(authoring);
    authoring = NULL;
    henka_scene_destroy(scene);
    scene = NULL;

    if (sandbox3d_game_authoring_open_project(
            project_root, &reopened_scene, &reopened_authoring) != HENKA_SUCCESS ||
        reopened_scene == NULL || reopened_authoring == NULL ||
        sandbox3d_game_authoring_get_scene_name(
            reopened_authoring,
            observed_name,
            sizeof(observed_name)) != HENKA_SUCCESS ||
        strcmp(observed_name, "Scene Rename Persisted") != 0 ||
        sandbox3d_game_authoring_can_undo(reopened_authoring) ||
        sandbox3d_game_authoring_can_redo(reopened_authoring) ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            reopened_authoring, document_id, &reopened_entity) != HENKA_SUCCESS ||
        reopened_entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_get_object_for_entity(
            reopened_authoring,
            reopened_entity,
            &reopened_document_id,
            &reopened_object) != HENKA_SUCCESS ||
        reopened_document_id != document_id ||
        strcmp(reopened_object.name, "Scene Rename Identity") != 0)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(reopened_authoring);
    henka_scene_destroy(reopened_scene);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove(manifest_file);
    (void)remove(scene_file);
    return success;
}

static bool test_scene_name_editor_draft_sync(void)
{
    sandbox3d_scene_name_editor editor = {0};
    char oversized_name[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES + 1U];
    char preserved_draft[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    char preserved_observed[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];

    if (sandbox3d_scene_name_editor_sync(&editor, "Main Scene") !=
            HENKA_SUCCESS ||
        strcmp(editor.edit_buffer, "Main Scene") != 0 ||
        strcmp(editor.observed_scene_name, "Main Scene") != 0 ||
        !editor.initialized)
    {
        return false;
    }

    (void)memcpy(editor.edit_buffer, "Unsaved Draft", sizeof("Unsaved Draft"));
    if (sandbox3d_scene_name_editor_sync(&editor, "Main Scene") !=
            HENKA_SUCCESS ||
        strcmp(editor.edit_buffer, "Unsaved Draft") != 0)
    {
        return false;
    }

    if (sandbox3d_scene_name_editor_sync(&editor, "Reloaded Scene") !=
            HENKA_SUCCESS ||
        strcmp(editor.edit_buffer, "Reloaded Scene") != 0 ||
        strcmp(editor.observed_scene_name, "Reloaded Scene") != 0)
    {
        return false;
    }

    (void)memcpy(editor.edit_buffer, "Keep Draft", sizeof("Keep Draft"));
    if (sandbox3d_scene_name_editor_sync(&editor, editor.edit_buffer) !=
            HENKA_SUCCESS ||
        strcmp(editor.edit_buffer, "Keep Draft") != 0 ||
        strcmp(editor.observed_scene_name, "Keep Draft") != 0)
    {
        return false;
    }

    (void)memcpy(preserved_draft, editor.edit_buffer, sizeof(preserved_draft));
    (void)memcpy(
        preserved_observed,
        editor.observed_scene_name,
        sizeof(preserved_observed));
    memset(oversized_name, 'x', sizeof(oversized_name));
    oversized_name[sizeof(oversized_name) - 1U] = '\0';
    if (sandbox3d_scene_name_editor_sync(&editor, oversized_name) !=
            HENKA_ERROR_LIMIT ||
        memcmp(editor.edit_buffer, preserved_draft, sizeof(preserved_draft)) != 0 ||
        memcmp(
            editor.observed_scene_name,
            preserved_observed,
            sizeof(preserved_observed)) != 0)
    {
        return false;
    }

    sandbox3d_scene_name_editor_reset(&editor);
    return !editor.initialized &&
        sandbox3d_scene_name_editor_sync(&editor, "Reloaded Scene") ==
            HENKA_SUCCESS &&
        strcmp(editor.edit_buffer, "Reloaded Scene") == 0;
}

static bool test_unsaved_scene_authoring_path(void)
{
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_result result;
    bool success = false;

    if (henka_scene_create(&scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    result = sandbox3d_game_authoring_create(scene, "", &authoring);
    if (result != HENKA_SUCCESS)
    {
        fprintf(stderr, "unsaved scene coordinator create returned %d\n", (int)result);
        goto cleanup;
    }
    if (authoring == NULL ||
        sandbox3d_game_authoring_get_relative_path(authoring) == NULL ||
        sandbox3d_game_authoring_get_relative_path(authoring)[0] != '\0' ||
        sandbox3d_game_authoring_get_object_count(authoring) != 0U ||
        (entity = henka_scene_create_entity_named(scene, "Unsaved Object")) ==
            HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &object_id) != HENKA_SUCCESS ||
        object_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_object_count(authoring) != 1U)
    {
        goto cleanup;
    }
    result = sandbox3d_game_authoring_save(authoring, "build/test_tmp");
    if (result != HENKA_ERROR_INVALID_ARGUMENT)
    {
        fprintf(stderr, "unsaved scene save returned %d\n", (int)result);
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &object_id, &object) != HENKA_SUCCESS ||
        strcmp(object.name, "Unsaved Object") != 0)
    {
        goto cleanup;
    }

    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    return success;
}

static bool test_scene_unsaved_change_authority(void)
{
    const char* project_root = "build/test_tmp/scene_dirty_authority";
    const char* scene_relative_path = "scene.hscene";
    const char* scene_file =
        "build/test_tmp/scene_dirty_authority/scene.hscene";
    const char* manifest_file =
        "build/test_tmp/scene_dirty_authority/henka.project";
    const char* blocked_project_root =
        "build/test_tmp/scene_dirty_authority_blocked_root";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_transform saved_transform;
    henka_transform changed_transform;
    bool has_unsaved_changes = false;
    bool success = false;
    FILE* blocked_root_file = NULL;

    (void)remove(scene_file);
    (void)remove(manifest_file);
    (void)remove(blocked_project_root);
    if (sandbox3d_test_make_directory(project_root) != 0 && errno != EEXIST)
    {
        goto cleanup;
    }
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(scene, "", &authoring) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes)
    {
        goto cleanup;
    }
    entity = henka_scene_create_entity_named(scene, "Dirty State Object");
    if (entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &object_id) != HENKA_SUCCESS ||
        object_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes)
    {
        goto cleanup;
    }
    if (henka_scene_get_entity_transform(scene, entity, &saved_transform) !=
        HENKA_SUCCESS ||
        sandbox3d_game_authoring_save_as(
            authoring, project_root, scene_relative_path) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        has_unsaved_changes)
    {
        goto cleanup;
    }

    changed_transform = saved_transform;
    changed_transform.position.x += 0.25f;
    if (henka_scene_set_entity_transform(
            scene, entity, changed_transform) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes)
    {
        goto cleanup;
    }

#if defined(_WIN32)
    if (fopen_s(&blocked_root_file, blocked_project_root, "wb") != 0)
    {
        blocked_root_file = NULL;
    }
#else
    blocked_root_file = fopen(blocked_project_root, "wb");
#endif
    if (blocked_root_file == NULL ||
        fputc('x', blocked_root_file) == EOF)
    {
        goto cleanup;
    }
    if (fclose(blocked_root_file) != 0)
    {
        blocked_root_file = NULL;
        goto cleanup;
    }
    blocked_root_file = NULL;
    if (sandbox3d_game_authoring_save(authoring, blocked_project_root) ==
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            scene_relative_path) != 0)
    {
        goto cleanup;
    }

    if (henka_scene_set_entity_transform(
            scene, entity, saved_transform) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        has_unsaved_changes)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    if (blocked_root_file != NULL)
    {
        (void)fclose(blocked_root_file);
    }
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove(scene_file);
    (void)remove(manifest_file);
    (void)remove(blocked_project_root);
    (void)sandbox3d_test_remove_directory(project_root);
    return success;
}

static bool test_close_save_stops_play_syncs_script_lock_and_refreshes_scene(void)
{
    const char* project_root = "build/test_tmp/close_save_transition";
    const char* scene_path = "build/test_tmp/close_save_transition/scene.hscene";
    const char* manifest_path = "build/test_tmp/close_save_transition/henka.project";
    const char* script_path = "build/test_tmp/close_save_transition/source.hks";
    const char* blocked_root = "build/test_tmp/close_save_transition_blocked";
    static const char initial_source[] = "fn OnUpdate() { }\n";
    static const char edited_source[] = "fn OnUpdate() { let saved = 7; }\n";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    sandbox3d_script_editor_model* script_editor = NULL;
    henka_audio_system* audio_system = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_transform transform;
    sandbox3d_close_save_state transition_state;
    FILE* script_file = NULL;
    FILE* blocked_file = NULL;
    char persisted_source[sizeof(edited_source)];
    const char* source = NULL;
    size_t source_size = 0U;
    bool scene_dirty = true;
    bool success = false;

    (void)remove(scene_path);
    (void)remove(manifest_path);
    (void)remove(script_path);
    (void)remove(blocked_root);
    if ((sandbox3d_test_make_directory(project_root) != 0 && errno != EEXIST) ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(scene, "", &authoring) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(scene, "Close Save Object")) ==
            HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(authoring, entity, &object_id) !=
            HENKA_SUCCESS ||
        object_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_save_as(
            authoring, project_root, "scene.hscene") != HENKA_SUCCESS ||
        henka_audio_system_create(&(henka_audio_system_config){0U}, &audio_system) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_set_audio_system(authoring, audio_system) !=
            HENKA_SUCCESS ||
        sandbox3d_script_editor_model_create(
            HENKA_SCRIPT_LANGUAGE_HENKASCRIPT, &script_editor) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &scene_dirty) != HENKA_SUCCESS || scene_dirty)
    {
        fprintf(stderr,
            "close-save fixture did not begin from a saved scene document\n");
        goto cleanup;
    }
#if defined(_WIN32)
    if (fopen_s(&script_file, script_path, "wb") != 0)
    {
        script_file = NULL;
    }
#else
    script_file = fopen(script_path, "wb");
#endif
    if (script_file == NULL ||
        fwrite(initial_source, 1U, sizeof(initial_source) - 1U, script_file) !=
            sizeof(initial_source) - 1U || fclose(script_file) != 0)
    {
        script_file = NULL;
        goto cleanup;
    }
    script_file = NULL;
    if (sandbox3d_script_editor_model_load_asset(
            script_editor, project_root, "source.hks") != HENKA_SUCCESS ||
        sandbox3d_script_editor_model_set_selection(
            script_editor, 0U, sizeof(initial_source) - 1U) != HENKA_SUCCESS ||
        sandbox3d_script_editor_model_replace_selection(
            script_editor, edited_source, sizeof(edited_source) - 1U) !=
            HENKA_SUCCESS ||
        !sandbox3d_script_editor_model_is_dirty(script_editor) ||
        sandbox3d_game_authoring_start_play(authoring) != HENKA_SUCCESS ||
        !sandbox3d_game_authoring_is_play_locked(authoring) ||
        sandbox3d_script_editor_model_set_play_active(script_editor, true) !=
            HENKA_SUCCESS ||
        !sandbox3d_script_editor_model_is_play_active(script_editor))
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &scene_dirty) != HENKA_ERROR_INVALID_STATE ||
        !scene_dirty)
    {
        fprintf(stderr,
            "scene dirty state during Play was not reported as unknown: result was not INVALID_STATE or output was not conservatively dirty\n");
        goto cleanup;
    }

    if (sandbox3d_document_transition_prepare_close_save(
            authoring, script_editor, &transition_state) != HENKA_SUCCESS ||
        transition_state.play_stop_result != HENKA_SUCCESS ||
        transition_state.scene_dirty_query_result != HENKA_SUCCESS ||
        transition_state.scene_dirty != SANDBOX3D_SCENE_DIRTY_CLEAN ||
        transition_state.play_locked ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        sandbox3d_script_editor_model_is_play_active(script_editor))
    {
        fprintf(stderr,
            "close-save prepare did not synchronize Play ownership: model_locked=%u authoring_locked=%u scene_dirty=%d\n",
            sandbox3d_script_editor_model_is_play_active(script_editor) ? 1U : 0U,
            sandbox3d_game_authoring_is_play_locked(authoring) ? 1U : 0U,
            (int)transition_state.scene_dirty);
        goto cleanup;
    }

#if defined(_WIN32)
    if (fopen_s(&blocked_file, blocked_root, "wb") != 0)
    {
        blocked_file = NULL;
    }
#else
    blocked_file = fopen(blocked_root, "wb");
#endif
    if (blocked_file == NULL || fputc('x', blocked_file) == EOF ||
        fclose(blocked_file) != 0)
    {
        blocked_file = NULL;
        goto cleanup;
    }
    blocked_file = NULL;
    if (sandbox3d_script_editor_model_save(
            script_editor, blocked_root, "source.hks") == HENKA_SUCCESS ||
        !sandbox3d_script_editor_model_is_dirty(script_editor) ||
        sandbox3d_script_editor_model_save(
            script_editor, project_root, "source.hks") != HENKA_SUCCESS ||
        sandbox3d_script_editor_model_is_dirty(script_editor) ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &scene_dirty) != HENKA_SUCCESS ||
        scene_dirty)
    {
        goto cleanup;
    }
#if defined(_WIN32)
    if (fopen_s(&script_file, script_path, "rb") != 0)
    {
        script_file = NULL;
    }
#else
    script_file = fopen(script_path, "rb");
#endif
    if (script_file == NULL)
    {
        fprintf(stderr, "close-save did not create the selected script file\n");
        goto cleanup;
    }
    source_size = fread(persisted_source, 1U, sizeof(persisted_source), script_file);
    {
        bool read_failed = ferror(script_file) != 0;
        if (fclose(script_file) != 0)
        {
            read_failed = true;
        }
        script_file = NULL;
        if (read_failed || source_size != sizeof(edited_source) - 1U ||
            memcmp(persisted_source, edited_source, sizeof(edited_source) - 1U) != 0)
        {
            fprintf(stderr,
                "close-save did not persist the exact edited source bytes to the selected script path\n");
            goto cleanup;
        }
    }
    if (sandbox3d_game_authoring_get_play_state(authoring) !=
            SANDBOX3D_PLAY_SESSION_STOPPED ||
        henka_scene_get_entity_transform(scene, entity, &transform) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    transform.position.x += 0.5f;
    if (henka_scene_set_entity_transform(scene, entity, transform) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_start_play(authoring) != HENKA_SUCCESS ||
        sandbox3d_script_editor_model_set_play_active(script_editor, true) !=
            HENKA_SUCCESS ||
        sandbox3d_document_transition_prepare_close_save(
            authoring, script_editor, &transition_state) != HENKA_SUCCESS ||
        transition_state.scene_dirty != SANDBOX3D_SCENE_DIRTY_MODIFIED ||
        transition_state.play_locked ||
        sandbox3d_script_editor_model_is_play_active(script_editor) ||
        sandbox3d_game_authoring_save(authoring, blocked_root) == HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &scene_dirty) != HENKA_SUCCESS || !scene_dirty ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &scene_dirty) != HENKA_SUCCESS || scene_dirty)
    {
        fprintf(stderr, "close-save scene dirty refresh or failed-save recovery failed\n");
        goto cleanup;
    }
    if (sandbox3d_script_editor_model_get_source(
            script_editor, &source, &source_size) != HENKA_SUCCESS ||
        source_size != sizeof(edited_source) - 1U ||
        memcmp(source, edited_source, source_size) != 0 ||
        strcmp(sandbox3d_script_editor_model_get_asset_path(script_editor),
            "source.hks") != 0)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    if (script_file != NULL)
    {
        (void)fclose(script_file);
    }
    if (blocked_file != NULL)
    {
        (void)fclose(blocked_file);
    }
    sandbox3d_script_editor_model_destroy(script_editor);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_audio_system_destroy(audio_system);
    (void)remove(scene_path);
    (void)remove(manifest_path);
    (void)remove(script_path);
    (void)remove(blocked_root);
    (void)sandbox3d_test_remove_directory(project_root);
    return success;
}

static bool test_unsaved_scene_save_as_preserves_independent_files(void)
{
    const char* project_root = "build/test_tmp/save_as_authoring_transaction";
    const char* first_relative_path = "new_scenes/first_scene.hscene";
    const char* second_relative_path = "second_scene.hscene";
    const char* blocked_relative_path = "blocked_scene.hscene";
    const char* first_scene_file =
        "build/test_tmp/save_as_authoring_transaction/new_scenes/first_scene.hscene";
    const char* first_scene_directory =
        "build/test_tmp/save_as_authoring_transaction/new_scenes";
    const char* second_scene_file =
        "build/test_tmp/save_as_authoring_transaction/second_scene.hscene";
    const char* blocked_scene_path =
        "build/test_tmp/save_as_authoring_transaction/blocked_scene.hscene";
    const char* manifest_file =
        "build/test_tmp/save_as_authoring_transaction/henka.project";
    const char* empty_root_working_directory =
        "build/test_tmp/save_as_authoring_transaction/empty_root_cwd";
    const char* empty_root_scene_file =
        "build/test_tmp/save_as_authoring_transaction/empty_root_cwd/empty_root_scene.hscene";
    const char* empty_root_manifest_file =
        "build/test_tmp/save_as_authoring_transaction/empty_root_cwd/henka.project";
    henka_scene* scene = NULL;
    henka_scene* reopened_scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    sandbox3d_game_authoring* reopened_authoring = NULL;
    henka_scene* opened_scene = NULL;
    sandbox3d_game_authoring* opened_authoring = NULL;
    henka_scene* startup_after_open_scene = NULL;
    sandbox3d_game_authoring* startup_after_open_authoring = NULL;
    henka_scene* rejected_scene = NULL;
    sandbox3d_game_authoring* rejected_authoring = NULL;
    henka_scene_document* first_saved_document = NULL;
    henka_scene_document* second_saved_document = NULL;
    henka_entity first_entity = HENKA_INVALID_ENTITY;
    henka_entity second_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id first_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id second_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_scene_environment_desc expected_open_environment =
        henka_scene_environment_default();
    henka_scene_environment_desc opened_environment;
    henka_scene_render_settings expected_open_render_settings =
        henka_scene_render_settings_default();
    henka_scene_render_settings opened_render_settings;
    henka_scene_render_resources expected_open_render_resources =
        henka_scene_render_resources_default();
    henka_scene_render_resources opened_render_resources;
    bool success = false;
    bool working_directory_changed = false;
    char original_working_directory[4096];
    const char* failure_stage = "preparing isolated test paths";
    henka_result blocked_save_result = HENKA_SUCCESS;

    expected_open_environment.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    expected_open_environment.intensity = 2.35f;
    expected_open_environment.time_of_day_hours = 19.5f;
    expected_open_environment.time_of_day_enabled = true;
    expected_open_environment.sun.enabled = true;
    expected_open_environment.sun.intensity = 3.6f;
    expected_open_render_settings.light_direction =
        henka_vec3_normalize((henka_vec3){-0.31f, -0.88f, -0.21f});
    expected_open_render_settings.light_intensity = 4.25f;
    expected_open_render_settings.fog.enabled = true;
    expected_open_render_settings.fog.density = 0.035f;
    expected_open_render_resources.local_light_active[1] = true;
    expected_open_render_resources.local_lights[1] =
        (henka_scene_light_desc){
            HENKA_SCENE_LIGHT_POINT,
            {2.0f, 3.0f, 4.0f},
            {0.0f, -1.0f, 0.0f},
            {0.7f, 0.8f, 1.0f},
            18.0f,
            16.0f,
            0.0f,
            0.0f,
            true, {0}};

    (void)remove(first_scene_file);
    (void)remove(second_scene_file);
    (void)remove(manifest_file);
    (void)remove(empty_root_scene_file);
    (void)remove(empty_root_manifest_file);
    failure_stage = "creating isolated test paths";
    if ((sandbox3d_test_remove_directory(empty_root_working_directory) != 0 &&
         errno != ENOENT) ||
        (sandbox3d_test_remove_directory(first_scene_directory) != 0 &&
         errno != ENOENT) ||
        (sandbox3d_test_remove_directory(blocked_scene_path) != 0 &&
         errno != ENOENT) ||
        (sandbox3d_test_make_directory(project_root) != 0 &&
         errno != EEXIST))
    {
        goto cleanup;
    }
    failure_stage = "creating the authoring scene and first object";
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_environment(
            scene, expected_open_environment) != HENKA_SUCCESS ||
        henka_scene_set_render_settings(
            scene, expected_open_render_settings) != HENKA_SUCCESS ||
        henka_scene_set_render_resources(
            scene, expected_open_render_resources) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(scene, "", &authoring) !=
            HENKA_SUCCESS ||
        (first_entity = henka_scene_create_entity_named(
             scene, "First Saved Object")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(
            authoring, first_entity, &first_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "saving the first scene beneath a missing destination directory";
    blocked_save_result = sandbox3d_game_authoring_save_as(
        authoring, project_root, first_relative_path);
    if (blocked_save_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "verifying the first nested scene and creating the second object";
    if (
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            first_relative_path) != 0 ||
        henka_scene_document_create(&first_saved_document) != HENKA_SUCCESS ||
        henka_scene_document_load_file(
            first_saved_document, project_root, first_relative_path) !=
            HENKA_SUCCESS ||
        henka_scene_document_get_object_count(first_saved_document) != 1U ||
        henka_scene_document_get_object(
            first_saved_document, first_id, &object) != HENKA_SUCCESS ||
        strcmp(object.name, "First Saved Object") != 0 ||
        (second_entity = henka_scene_create_entity_named(
             scene, "Second Saved Object")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(
            authoring, second_entity, &second_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save_as(
            authoring, project_root, second_relative_path) != HENKA_SUCCESS ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0 ||
        henka_scene_document_create(&second_saved_document) != HENKA_SUCCESS ||
        henka_scene_document_load_file(
            second_saved_document, project_root, second_relative_path) !=
            HENKA_SUCCESS ||
        henka_scene_document_get_object_count(first_saved_document) != 1U ||
        henka_scene_document_get_object_count(second_saved_document) != 2U ||
        henka_scene_document_get_object(
            second_saved_document, second_id, &object) != HENKA_SUCCESS ||
        strcmp(object.name, "Second Saved Object") != 0 ||
        sandbox3d_game_authoring_save_as(
            authoring, project_root, "../save_as_escape.hscene") !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 2U)
    {
        goto cleanup;
    }

    failure_stage = "rejecting overwrite of an independent Save As target";
    blocked_save_result = sandbox3d_game_authoring_save_as(
        authoring, project_root, first_relative_path);
    if (blocked_save_result != HENKA_ERROR_INVALID_ARGUMENT ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 2U ||
        henka_scene_document_load_file(
            first_saved_document, project_root, first_relative_path) !=
            HENKA_SUCCESS ||
        henka_scene_document_get_object_count(first_saved_document) != 1U ||
        henka_scene_document_get_object(
            first_saved_document, first_id, &object) != HENKA_SUCCESS ||
        strcmp(object.name, "First Saved Object") != 0)
    {
        fprintf(stderr, "Save As overwrote an existing independent scene\n");
        goto cleanup;
    }

    /* A directory at the requested scene path must be rejected before either
     * the scene file or startup-scene manifest is published. */
    failure_stage = "creating the blocked scene-file target";
    if (sandbox3d_test_make_directory(blocked_scene_path) != 0)
    {
        goto cleanup;
    }
    failure_stage = "rejecting the blocked Save As target";
    blocked_save_result = sandbox3d_game_authoring_save_as(
        authoring, project_root, blocked_relative_path);
    if (blocked_save_result == HENKA_SUCCESS)
    {
        fprintf(stderr, "blocked Save As unexpectedly succeeded\n");
        goto cleanup;
    }
    failure_stage = "preserving live authoring state after blocked Save As";
    if (strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 2U)
    {
        goto cleanup;
    }

    henka_scene_document_destroy(first_saved_document);
    first_saved_document = NULL;
    failure_stage = "preserving the prior scene file and rejecting an empty path";
    if (henka_scene_document_create(&first_saved_document) != HENKA_SUCCESS ||
        henka_scene_document_load_file(
            first_saved_document, project_root, first_relative_path) !=
            HENKA_SUCCESS ||
        henka_scene_document_get_object_count(first_saved_document) != 1U ||
        henka_scene_document_get_object(
            first_saved_document, first_id, &object) != HENKA_SUCCESS ||
        strcmp(object.name, "First Saved Object") != 0 ||
        sandbox3d_game_authoring_save_as(
            authoring, project_root, "") != HENKA_ERROR_INVALID_ARGUMENT ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 2U)
    {
        goto cleanup;
    }

    failure_stage = "isolating an empty-project-root Save As call";
    if (sandbox3d_test_make_directory(empty_root_working_directory) != 0 ||
        sandbox3d_test_get_current_directory(
            original_working_directory,
            sizeof(original_working_directory)) == NULL ||
        sandbox3d_test_change_directory(empty_root_working_directory) != 0)
    {
        goto cleanup;
    }
    working_directory_changed = true;
    blocked_save_result = sandbox3d_game_authoring_save_as(
        authoring, "", "empty_root_scene.hscene");
    if (sandbox3d_test_change_directory(original_working_directory) != 0)
    {
        fprintf(stderr, "could not restore the authoring test working directory\n");
        goto cleanup;
    }
    working_directory_changed = false;
    failure_stage = "rejecting an empty project root without publishing files";
    {
        FILE* unexpected_scene = fopen(empty_root_scene_file, "rb");
        FILE* unexpected_manifest = fopen(empty_root_manifest_file, "rb");
        const bool unexpected_scene_exists = unexpected_scene != NULL;
        const bool unexpected_manifest_exists = unexpected_manifest != NULL;
        const bool unexpected_output =
            unexpected_scene_exists || unexpected_manifest_exists;
        if (unexpected_scene != NULL) fclose(unexpected_scene);
        if (unexpected_manifest != NULL) fclose(unexpected_manifest);
        if (blocked_save_result != HENKA_ERROR_INVALID_ARGUMENT ||
            unexpected_output ||
            strcmp(
                sandbox3d_game_authoring_get_relative_path(authoring),
                second_relative_path) != 0 ||
            sandbox3d_game_authoring_get_object_count(authoring) != 2U)
        {
            fprintf(
                stderr,
                "empty-root Save As result=%d; scene_published=%s; manifest_published=%s; active_path='%s'; object_count=%zu\n",
                (int)blocked_save_result,
                unexpected_scene_exists ? "yes" : "no",
                unexpected_manifest_exists ? "yes" : "no",
                sandbox3d_game_authoring_get_relative_path(authoring),
                sandbox3d_game_authoring_get_object_count(authoring));
            goto cleanup;
        }
    }

    sandbox3d_game_authoring_destroy(authoring);
    authoring = NULL;
    henka_scene_destroy(scene);
    scene = NULL;
    failure_stage = "reopening the project from its persisted startup-scene manifest";
    if (sandbox3d_game_authoring_open_project(
            project_root, &reopened_scene, &reopened_authoring) !=
            HENKA_SUCCESS ||
        reopened_scene == NULL || reopened_authoring == NULL ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(reopened_authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(reopened_authoring) != 2U)
    {
        goto cleanup;
    }
    failure_stage = "opening an explicit independent scene without changing the startup scene";
    if (sandbox3d_game_authoring_open_scene(
            project_root,
            first_relative_path,
            &opened_scene,
            &opened_authoring) != HENKA_SUCCESS ||
        opened_scene == NULL || opened_authoring == NULL ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(opened_authoring),
            first_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(opened_authoring) != 1U)
    {
        goto cleanup;
    }
    failure_stage = "restoring the opened scene environment and render authorities";
    if (henka_scene_get_environment(
            opened_scene, &opened_environment) != HENKA_SUCCESS ||
        henka_scene_get_render_settings(
            opened_scene, &opened_render_settings) != HENKA_SUCCESS ||
        henka_scene_get_render_resources(
            opened_scene, &opened_render_resources) != HENKA_SUCCESS ||
        opened_environment.mode != expected_open_environment.mode ||
        opened_environment.intensity != expected_open_environment.intensity ||
        opened_environment.time_of_day_hours !=
            expected_open_environment.time_of_day_hours ||
        opened_environment.time_of_day_enabled !=
            expected_open_environment.time_of_day_enabled ||
        opened_environment.sun.enabled != expected_open_environment.sun.enabled ||
        opened_environment.sun.intensity !=
            expected_open_environment.sun.intensity ||
        opened_render_settings.light_intensity !=
            expected_open_render_settings.light_intensity ||
        opened_render_settings.fog.enabled !=
            expected_open_render_settings.fog.enabled ||
        opened_render_settings.fog.density !=
            expected_open_render_settings.fog.density ||
        !opened_render_resources.local_light_active[1] ||
        opened_render_resources.local_lights[1].intensity !=
            expected_open_render_resources.local_lights[1].intensity)
    {
        goto cleanup;
    }
    {
        henka_entity opened_first_entity = HENKA_INVALID_ENTITY;
        henka_entity reloaded_first_entity = HENKA_INVALID_ENTITY;
        if (sandbox3d_game_authoring_get_entity_for_document_id(
                opened_authoring, first_id, &opened_first_entity) !=
                HENKA_SUCCESS ||
            strcmp(
                henka_scene_get_entity_name(opened_scene, opened_first_entity),
                "First Saved Object") != 0)
        {
            goto cleanup;
        }
        failure_stage = "preparing a changed file at the explicitly opened path";
        if (henka_scene_document_load_file(
                first_saved_document,
                project_root,
                first_relative_path) != HENKA_SUCCESS ||
            henka_scene_document_get_object(
                first_saved_document, first_id, &object) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        (void)snprintf(object.name, sizeof(object.name), "%s", "Reloaded First Object");
        if (henka_scene_document_set_object(
                first_saved_document, &object) != HENKA_SUCCESS ||
            henka_scene_document_save_file(
                first_saved_document,
                project_root,
                first_relative_path) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        failure_stage = "reloading the explicitly opened scene rather than the startup scene";
        if (sandbox3d_game_authoring_reload(
                opened_authoring, project_root) != HENKA_SUCCESS ||
            strcmp(
                sandbox3d_game_authoring_get_relative_path(opened_authoring),
                first_relative_path) != 0 ||
            sandbox3d_game_authoring_get_entity_for_document_id(
                opened_authoring, first_id, &reloaded_first_entity) != HENKA_SUCCESS ||
            reloaded_first_entity != opened_first_entity ||
            strcmp(
                henka_scene_get_entity_name(opened_scene, reloaded_first_entity),
                "Reloaded First Object") != 0)
        {
            goto cleanup;
        }
    }
    failure_stage = "rejecting an escaping Open Scene path without returning partial candidates";
    if (sandbox3d_game_authoring_open_scene(
            project_root,
            "../save_as_escape.hscene",
            &rejected_scene,
            &rejected_authoring) != HENKA_ERROR_INVALID_ARGUMENT ||
        rejected_scene != NULL || rejected_authoring != NULL)
    {
        goto cleanup;
    }
    failure_stage = "rejecting a missing explicit Open Scene path instead of using the startup scene";
    rejected_scene = opened_scene;
    rejected_authoring = opened_authoring;
    if (sandbox3d_game_authoring_open_scene(
            project_root,
            NULL,
            &rejected_scene,
            &rejected_authoring) != HENKA_ERROR_INVALID_ARGUMENT ||
        rejected_scene != NULL || rejected_authoring != NULL)
    {
        goto cleanup;
    }
    failure_stage = "verifying explicit Open Scene left the startup manifest unchanged";
    if (sandbox3d_game_authoring_open_project(
            project_root,
            &startup_after_open_scene,
            &startup_after_open_authoring) != HENKA_SUCCESS ||
        startup_after_open_scene == NULL ||
        startup_after_open_authoring == NULL ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(
                startup_after_open_authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(
            startup_after_open_authoring) != 2U)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    if (working_directory_changed)
    {
        if (sandbox3d_test_change_directory(original_working_directory) != 0)
        {
            fprintf(stderr, "could not restore the authoring test working directory\n");
            success = false;
        }
        else
        {
            working_directory_changed = false;
        }
    }
    if (!success)
    {
        fprintf(
            stderr,
            "Save As/Open Scene regression failed during %s (blocked result=%d).\n",
            failure_stage,
            (int)blocked_save_result);
    }
    sandbox3d_game_authoring_destroy(reopened_authoring);
    henka_scene_destroy(reopened_scene);
    sandbox3d_game_authoring_destroy(opened_authoring);
    henka_scene_destroy(opened_scene);
    sandbox3d_game_authoring_destroy(startup_after_open_authoring);
    henka_scene_destroy(startup_after_open_scene);
    sandbox3d_game_authoring_destroy(rejected_authoring);
    henka_scene_destroy(rejected_scene);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(first_saved_document);
    henka_scene_document_destroy(second_saved_document);
    (void)remove(first_scene_file);
    (void)remove(second_scene_file);
    (void)remove(manifest_file);
    (void)remove(empty_root_scene_file);
    (void)remove(empty_root_manifest_file);
    (void)sandbox3d_test_remove_directory(empty_root_working_directory);
    (void)sandbox3d_test_remove_directory(first_scene_directory);
    (void)sandbox3d_test_remove_directory(blocked_scene_path);
    (void)sandbox3d_test_remove_directory(project_root);
    return success;
}

static bool test_open_scene_rehydrates_inline_material_shader(void)
{
    const char* project_root = "build/test_tmp/open_scene_inline_material";
    const char* relative_path = "inline_material.hscene";
    const char* scene_file =
        "build/test_tmp/open_scene_inline_material/inline_material.hscene";
    const char* manifest_file =
        "build/test_tmp/open_scene_inline_material/henka.project";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* assets = NULL;
    henka_shader* basic_shader = NULL;
    henka_scene* source_scene = NULL;
    sandbox3d_game_authoring* source_authoring = NULL;
    henka_scene_document* persisted_document = NULL;
    henka_scene* opened_scene = NULL;
    sandbox3d_game_authoring* opened_authoring = NULL;
    henka_entity source_entity = HENKA_INVALID_ENTITY;
    henka_entity opened_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object persisted_object;
    henka_material source_material = henka_material_default();
    henka_material opened_material;
    henka_scene_environment_desc source_environment;
    henka_scene_environment_desc persisted_environment;
    henka_scene_environment_desc opened_environment;
    henka_vec3 expected_derived_moon_direction;
    henka_result open_result = HENKA_SUCCESS;
    henka_result unsaved_result = HENKA_SUCCESS;
    bool opened_has_unsaved_changes = false;
    bool success = false;

    (void)remove(scene_file);
    (void)remove(manifest_file);
    if (sandbox3d_test_make_directory(project_root) != 0 && errno != EEXIST)
    {
        goto cleanup;
    }

    config.application_name = "Henka Open Scene Inline Material Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    config.user_data_base_path = project_root;
    config.window_start_hidden = true;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        (assets = henka_engine_get_asset_manager(engine)) == NULL ||
        henka_assets_load_shader(
            assets,
            "assets/shaders/basic_lit.vert",
            "assets/shaders/basic_lit.frag",
            &basic_shader) != HENKA_SUCCESS ||
        basic_shader == NULL ||
        henka_scene_create(&source_scene) != HENKA_SUCCESS ||
        (source_entity = henka_scene_create_entity_named(
             source_scene, "Inline Material Object")) == HENKA_INVALID_ENTITY)
    {
        goto cleanup;
    }

    if (henka_scene_get_environment(source_scene, &source_environment) !=
            HENKA_SUCCESS ||
        !source_environment.sun.manual_direction ||
        source_environment.moon.manual_direction ||
        fabsf(source_environment.moon.direction.x - 0.4f) > 0.0001f ||
        fabsf(source_environment.moon.direction.y - 1.0f) > 0.0001f ||
        fabsf(source_environment.moon.direction.z - 0.2f) > 0.0001f)
    {
        fprintf(stderr,
            "inline-material Open Scene fixture no longer starts with the default derived moon state\n");
        goto cleanup;
    }

    source_material.shader = basic_shader;
    source_material.base_color.x = 0.22f;
    source_material.base_color.y = 0.47f;
    source_material.base_color.z = 0.73f;
    if (henka_scene_set_entity_material(
            source_scene, source_entity, source_material) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create_with_engine(
            source_scene, "", engine, &source_authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            source_authoring, source_entity, &document_id) != HENKA_SUCCESS ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_save_as(
            source_authoring, project_root, relative_path) != HENKA_SUCCESS ||
        henka_scene_document_create(&persisted_document) != HENKA_SUCCESS ||
        henka_scene_document_load_file(
            persisted_document, project_root, relative_path) != HENKA_SUCCESS ||
        henka_scene_document_get_environment(
            persisted_document, &persisted_environment) != HENKA_SUCCESS ||
        persisted_environment.moon.manual_direction ||
        fabsf(persisted_environment.moon.direction.x - 0.4f) > 0.0001f ||
        fabsf(persisted_environment.moon.direction.y - 1.0f) > 0.0001f ||
        fabsf(persisted_environment.moon.direction.z - 0.2f) > 0.0001f ||
        henka_scene_document_get_object(
            persisted_document, document_id, &persisted_object) != HENKA_SUCCESS ||
        persisted_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_NONE ||
        !persisted_object.renderer.material_override)
    {
        goto cleanup;
    }

    sandbox3d_game_authoring_destroy(source_authoring);
    source_authoring = NULL;
    henka_scene_destroy(source_scene);
    source_scene = NULL;

    open_result = sandbox3d_game_authoring_open_scene_with_engine(
        project_root,
        relative_path,
        engine,
        &opened_scene,
        &opened_authoring);
    if (open_result != HENKA_SUCCESS || opened_scene == NULL ||
        opened_authoring == NULL ||
        sandbox3d_game_authoring_get_object_count(opened_authoring) != 1U ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            opened_authoring, document_id, &opened_entity) != HENKA_SUCCESS ||
        opened_entity == HENKA_INVALID_ENTITY ||
        strcmp(
            henka_scene_get_entity_name(opened_scene, opened_entity),
            "Inline Material Object") != 0 ||
        henka_scene_get_entity_material(
            opened_scene, opened_entity, &opened_material) != HENKA_SUCCESS ||
        opened_material.shader != basic_shader ||
        fabsf(opened_material.base_color.x - source_material.base_color.x) > 0.0001f ||
        fabsf(opened_material.base_color.y - source_material.base_color.y) > 0.0001f ||
        fabsf(opened_material.base_color.z - source_material.base_color.z) > 0.0001f)
    {
        fprintf(
            stderr,
            "engine-backed Open Scene did not restore inline material values and shader authority (result=%d)\n",
            (int)open_result);
        goto cleanup;
    }

    if (henka_scene_get_environment(opened_scene, &opened_environment) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    expected_derived_moon_direction = henka_vec3_scale(
        henka_vec3_normalize(source_environment.sun.direction), -1.0f);
    if (opened_environment.moon.manual_direction ||
        fabsf(opened_environment.moon.direction.x -
            expected_derived_moon_direction.x) > 0.0001f ||
        fabsf(opened_environment.moon.direction.y -
            expected_derived_moon_direction.y) > 0.0001f ||
        fabsf(opened_environment.moon.direction.z -
            expected_derived_moon_direction.z) > 0.0001f)
    {
        fprintf(stderr,
            "Open Scene did not restore the derived moon direction from its saved sun state\n");
        goto cleanup;
    }

    unsaved_result = sandbox3d_game_authoring_has_unsaved_changes(
        opened_authoring, &opened_has_unsaved_changes);
    if (unsaved_result != HENKA_SUCCESS || opened_has_unsaved_changes)
    {
        fprintf(
            stderr,
            "freshly opened scene baseline mismatch (result=%d, unsaved=%s)\n",
            (int)unsaved_result,
            opened_has_unsaved_changes ? "true" : "false");
        goto cleanup;
    }

    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(opened_authoring);
    henka_scene_destroy(opened_scene);
    henka_scene_document_destroy(persisted_document);
    sandbox3d_game_authoring_destroy(source_authoring);
    henka_scene_destroy(source_scene);
    henka_engine_destroy(engine);
    (void)remove(scene_file);
    (void)remove(manifest_file);
    (void)sandbox3d_test_remove_directory(project_root);
    return success;
}

static bool test_engine_backed_unsaved_scene_runs_user_data_script(void)
{
    const char* test_root = "build/test_tmp";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_scene_document_behavior behavior;
    henka_scene_document_id document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity entity = HENKA_INVALID_ENTITY;
    char script_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES * 2U] = {0};
    const char* user_data_root;
    int written;
    bool script_created = false;
    bool success = false;

    config.application_name = "Henka Unsaved Scene Script Root Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    config.user_data_base_path = test_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
             scene, "Unsaved Script Object")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create_with_engine(
            scene, "", engine, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        goto cleanup;
    }

    user_data_root = henka_engine_get_user_data_base_path(engine);
    if (user_data_root == NULL || user_data_root[0] == '\0' ||
        sandbox3d_game_authoring_attach_script_template(
            authoring,
            user_data_root,
            entity,
            HENKA_SCRIPT_LANGUAGE_LUA) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_behavior_at_for_entity(
            authoring, entity, 0U, &behavior) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    written = snprintf(
        script_path,
        sizeof(script_path),
        "%s/%s",
        user_data_root,
        behavior.asset_path);
    if (written < 0 || (size_t)written >= sizeof(script_path))
    {
        goto cleanup;
    }
    script_created = true;

    if (sandbox3d_game_authoring_start_play(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_play_state(authoring) !=
            SANDBOX3D_PLAY_SESSION_RUNNING)
    {
        fprintf(stderr,
            "engine-backed unsaved-scene Play did not resolve its user-data script root\n");
        goto cleanup;
    }
    success = true;

cleanup:
    if (authoring != NULL && sandbox3d_game_authoring_is_play_locked(authoring))
    {
        (void)sandbox3d_game_authoring_stop_play(authoring);
    }
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    if (script_created && remove(script_path) != 0)
    {
        success = false;
    }
    return success;
}

static bool test_invalid_project_manifest_keeps_editor_available(void)
{
    static const char* invalid_manifest_texts[] = {
        "schema_version=999\nstartup_scene=fallback.hscene\n",
        "startup_scene=fallback.hscene\n"};
    char project_root[192];
    char manifest_path[256];
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    char actual_manifest_text[128];
    size_t index;
    bool root_created = false;
    bool success = false;

    if (snprintf(
            project_root,
            sizeof(project_root),
            "build/test_tmp/invalid_project_manifest_%lu",
            (unsigned long)sandbox3d_test_process_id()) < 0 ||
        snprintf(
            manifest_path,
            sizeof(manifest_path),
            "%s/henka.project",
            project_root) < 0 ||
        sandbox3d_test_make_directory(project_root) != 0)
    {
        return false;
    }
    root_created = true;
    config.application_name = "Henka Invalid Project Manifest Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.window_start_hidden = true;
    config.asset_base_path = ".";
    config.user_data_base_path = project_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    for (index = 0U;
         index < sizeof(invalid_manifest_texts) /
             sizeof(invalid_manifest_texts[0]);
         ++index)
    {
        if (!test_prefab_write_text_file(
                manifest_path, invalid_manifest_texts[index]) ||
            henka_scene_create(&scene) != HENKA_SUCCESS ||
            (entity = henka_scene_create_entity_named(
                 scene, "Authored Startup Fallback")) == HENKA_INVALID_ENTITY ||
            sandbox3d_game_authoring_create_with_engine(
                scene, "fallback.hscene", engine, &authoring) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_register_entity(
                authoring, entity, &document_id) != HENKA_SUCCESS ||
            document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
        {
            goto cleanup;
        }

        /* Startup-scene recovery may reject this saved manifest, but that
         * must not prevent the editor from opening on its current authored
         * scene. The ordinary load path remains responsible for reporting
         * the invalid saved startup state and retaining this scene. */
        if (sandbox3d_game_authoring_load(authoring, project_root) ==
                HENKA_SUCCESS ||
            strcmp(
                sandbox3d_game_authoring_get_relative_path(authoring),
                "fallback.hscene") != 0 ||
            sandbox3d_game_authoring_get_object_count(authoring) != 1U ||
            !henka_scene_is_entity_valid(scene, entity) ||
            strcmp(
                henka_scene_get_entity_name(scene, entity),
                "Authored Startup Fallback") != 0)
        {
            goto cleanup;
        }

        {
            FILE* manifest_file = fopen(manifest_path, "rb");
            const size_t expected_length = strlen(invalid_manifest_texts[index]);
            const size_t actual_length = manifest_file != NULL
                ? fread(actual_manifest_text, 1U, sizeof(actual_manifest_text),
                    manifest_file)
                : 0U;
            bool read_failed = manifest_file == NULL;
            if (manifest_file != NULL)
            {
                if (ferror(manifest_file) != 0)
                {
                    read_failed = true;
                }
                if (fclose(manifest_file) != 0)
                {
                    read_failed = true;
                }
            }
            if (read_failed || actual_length != expected_length ||
                memcmp(
                    actual_manifest_text,
                    invalid_manifest_texts[index],
                    expected_length) != 0)
            {
                goto cleanup;
            }
        }

        sandbox3d_game_authoring_destroy(authoring);
        authoring = NULL;
        henka_scene_destroy(scene);
        scene = NULL;
    }
    success = true;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    if (root_created)
    {
        (void)remove(manifest_path);
        if (sandbox3d_test_remove_directory(project_root) != 0)
        {
            success = false;
        }
    }
    return success;
}

static bool test_project_startup_scene_selection(void)
{
    char project_root[192];
    char manifest_path[256];
    char first_scene_path[256];
    char second_scene_path[256];
    char collision_scene_path[256];
    char collision_scene_snapshot_path[256];
    char blocked_project_root[256];
    char startup_scene_path[192];
    const char* first_relative_path = "first_scene.hscene";
    const char* second_relative_path = "second_scene.hscene";
    const char* collision_relative_path = "henka.project.henka-tmp";
    henka_scene* scene = NULL;
    henka_scene* reopened_scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    sandbox3d_game_authoring* reopened_authoring = NULL;
    henka_scene_document* collision_document = NULL;
    henka_settings* manifest = NULL;
    FILE* blocked_root_file = NULL;
    henka_entity first_entity = HENKA_INVALID_ENTITY;
    henka_entity second_entity = HENKA_INVALID_ENTITY;
    henka_entity third_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id first_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id second_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id third_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    bool success = false;
    bool root_created = false;
    bool has_unsaved_changes = false;

    if (snprintf(
            project_root,
            sizeof(project_root),
            "build/test_tmp/project_startup_scene_selection_%lu",
            (unsigned long)sandbox3d_test_process_id()) < 0 ||
        snprintf(
            manifest_path,
            sizeof(manifest_path),
            "%s/henka.project",
            project_root) < 0 ||
        snprintf(
            first_scene_path,
            sizeof(first_scene_path),
            "%s/%s",
            project_root,
            first_relative_path) < 0 ||
        snprintf(
            second_scene_path,
            sizeof(second_scene_path),
            "%s/%s",
            project_root,
            second_relative_path) < 0 ||
        snprintf(
            collision_scene_path,
            sizeof(collision_scene_path),
            "%s/%s",
            project_root,
            collision_relative_path) < 0 ||
        snprintf(
            collision_scene_snapshot_path,
            sizeof(collision_scene_snapshot_path),
            "%s/startup_collision_snapshot.bin",
            project_root) < 0 ||
        snprintf(
            blocked_project_root,
            sizeof(blocked_project_root),
            "%s_blocked",
            project_root) < 0)
    {
        return false;
    }
    if (sandbox3d_test_make_directory(project_root) != 0)
    {
        fprintf(stderr, "startup-scene test could not create its unique fixture root\n");
        return false;
    }
    root_created = true;

    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(scene, "", &authoring) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    first_entity = henka_scene_create_entity_named(scene, "First Scene Object");
    if (first_entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(
            authoring, first_entity, &first_document_id) != HENKA_SUCCESS ||
        first_document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_save_as(
            authoring, project_root, first_relative_path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    second_entity = henka_scene_create_entity_named(scene, "Second Scene Object");
    if (second_entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(
            authoring, second_entity, &second_document_id) != HENKA_SUCCESS ||
        second_document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_save_as(
            authoring, project_root, second_relative_path) != HENKA_SUCCESS ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 2U)
    {
        goto cleanup;
    }

    if (sandbox3d_game_authoring_validate_scene_document_path(
            project_root, first_relative_path) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_validate_scene_document_path(
            project_root, "../escape.hscene") == HENKA_SUCCESS)
    {
        goto cleanup;
    }

    if (henka_settings_create(&manifest) != HENKA_SUCCESS ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        henka_settings_set_string(
            manifest, "future_project_option", "preserved") != HENKA_SUCCESS ||
        henka_settings_save_file(manifest, manifest_path) != HENKA_SUCCESS ||
        henka_scene_document_create(&collision_document) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        henka_scene_document_object collision_object =
            henka_scene_document_object_default();
        henka_scene_document_id collision_object_id =
            HENKA_INVALID_SCENE_DOCUMENT_ID;
        if (henka_scene_document_add_object(
                collision_document,
                &collision_object,
                &collision_object_id) != HENKA_SUCCESS ||
            collision_object_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
            henka_scene_document_save_file(
                collision_document,
                project_root,
                collision_relative_path) != HENKA_SUCCESS ||
            !test_prefab_copy_file(
                collision_scene_path,
                collision_scene_snapshot_path) ||
            sandbox3d_game_authoring_set_startup_scene(
                authoring, project_root, collision_relative_path) !=
                HENKA_SUCCESS ||
            sandbox3d_game_authoring_get_startup_scene(
                authoring, startup_scene_path, sizeof(startup_scene_path)) !=
                HENKA_SUCCESS ||
            strcmp(startup_scene_path, collision_relative_path) != 0 ||
            !sandbox3d_game_authoring_has_unsaved_project_settings(authoring) ||
            sandbox3d_game_authoring_has_unsaved_changes(
                authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
            !has_unsaved_changes ||
            henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
            strcmp(
                henka_settings_get_string(manifest, "startup_scene", ""),
                second_relative_path) != 0 ||
            !sandbox3d_test_files_equal(
                collision_scene_path,
                collision_scene_snapshot_path))
        {
            goto cleanup;
        }
    }
    henka_scene_document_destroy(collision_document);
    collision_document = NULL;
    if (sandbox3d_game_authoring_set_startup_scene(
            authoring, project_root, first_relative_path) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene_path, sizeof(startup_scene_path)) !=
            HENKA_SUCCESS ||
        strcmp(startup_scene_path, first_relative_path) != 0 ||
        !sandbox3d_game_authoring_has_unsaved_project_settings(authoring) ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(
            henka_settings_get_string(manifest, "startup_scene", ""),
            second_relative_path) != 0 ||
        !sandbox3d_test_files_equal(
            collision_scene_path,
            collision_scene_snapshot_path) ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 2U)
    {
        goto cleanup;
    }

    if (sandbox3d_game_authoring_set_startup_scene(
            authoring, project_root, "missing_scene.hscene") == HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene_path, sizeof(startup_scene_path)) !=
            HENKA_SUCCESS ||
        strcmp(startup_scene_path, first_relative_path) != 0 ||
        !sandbox3d_game_authoring_has_unsaved_project_settings(authoring))
    {
        goto cleanup;
    }

#if defined(_MSC_VER)
    if (fopen_s(&blocked_root_file, blocked_project_root, "wb") != 0)
#else
    blocked_root_file = fopen(blocked_project_root, "wb");
    if (blocked_root_file == NULL)
#endif
    {
        goto cleanup;
    }
    if (fwrite("blocked", 1U, 7U, blocked_root_file) != 7U)
    {
        (void)fclose(blocked_root_file);
        blocked_root_file = NULL;
        goto cleanup;
    }
    if (fclose(blocked_root_file) != 0)
    {
        blocked_root_file = NULL;
        goto cleanup;
    }
    blocked_root_file = NULL;
    if (sandbox3d_game_authoring_save(authoring, blocked_project_root) ==
            HENKA_SUCCESS ||
        !sandbox3d_game_authoring_has_unsaved_project_settings(authoring) ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(
            henka_settings_get_string(manifest, "startup_scene", ""),
            second_relative_path) != 0 ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 2U)
    {
        goto cleanup;
    }
    (void)remove(blocked_project_root);

    if (sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_project_settings(authoring) ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        has_unsaved_changes ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(
            henka_settings_get_string(manifest, "startup_scene", ""),
            first_relative_path) != 0 ||
        strcmp(
            henka_settings_get_string(
                manifest, "future_project_option", ""),
            "preserved") != 0)
    {
        goto cleanup;
    }

    if (sandbox3d_game_authoring_set_startup_scene(
            authoring, project_root, collision_relative_path) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_reload(authoring, blocked_project_root) ==
            HENKA_SUCCESS ||
        !sandbox3d_game_authoring_has_unsaved_project_settings(authoring) ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene_path, sizeof(startup_scene_path)) !=
            HENKA_SUCCESS ||
        strcmp(startup_scene_path, collision_relative_path) != 0 ||
        sandbox3d_game_authoring_reload(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_project_settings(authoring) ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene_path, sizeof(startup_scene_path)) !=
            HENKA_SUCCESS ||
        strcmp(startup_scene_path, first_relative_path) != 0 ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0)
    {
        goto cleanup;
    }

    if (sandbox3d_game_authoring_set_startup_scene(
            authoring, project_root, collision_relative_path) != HENKA_SUCCESS ||
        !sandbox3d_game_authoring_has_unsaved_project_settings(authoring) ||
        sandbox3d_game_authoring_discard_project_settings(authoring) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene_path, sizeof(startup_scene_path)) !=
            HENKA_SUCCESS ||
        strcmp(startup_scene_path, first_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_project_settings(authoring))
    {
        goto cleanup;
    }

    henka_settings_destroy(manifest);
    manifest = NULL;
    if (henka_settings_create(&manifest) != HENKA_SUCCESS ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(
            henka_settings_get_string(manifest, "startup_scene", ""),
            first_relative_path) != 0 ||
        strcmp(
            henka_settings_get_string(
                manifest, "future_project_option", ""),
            "preserved") != 0 ||
        sandbox3d_game_authoring_set_startup_scene(
            authoring, project_root, "missing_scene.hscene") == HENKA_SUCCESS ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(
            henka_settings_get_string(manifest, "startup_scene", ""),
            first_relative_path) != 0 ||
        sandbox3d_game_authoring_open_project(
            project_root, &reopened_scene, &reopened_authoring) !=
            HENKA_SUCCESS ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(reopened_authoring),
            first_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(reopened_authoring) != 1U)
    {
        goto cleanup;
    }

    third_entity = henka_scene_create_entity_named(
        scene, "Saved After Startup Choice");
    if (third_entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_register_entity(
            authoring, third_entity, &third_document_id) != HENKA_SUCCESS ||
        third_document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_save(authoring, project_root) !=
            HENKA_SUCCESS ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            second_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 3U ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(
            henka_settings_get_string(manifest, "startup_scene", ""),
            first_relative_path) != 0 ||
        strcmp(
            henka_settings_get_string(
                manifest, "future_project_option", ""),
            "preserved") != 0)
    {
        goto cleanup;
    }

    sandbox3d_game_authoring_destroy(reopened_authoring);
    reopened_authoring = NULL;
    henka_scene_destroy(reopened_scene);
    reopened_scene = NULL;
    if (sandbox3d_game_authoring_open_project(
            project_root, &reopened_scene, &reopened_authoring) !=
            HENKA_SUCCESS ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(reopened_authoring),
            first_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(reopened_authoring) != 1U)
    {
        goto cleanup;
    }

    if (sandbox3d_game_authoring_set_startup_scene(
            reopened_authoring, project_root, collision_relative_path) !=
            HENKA_SUCCESS ||
        !sandbox3d_game_authoring_has_unsaved_project_settings(
            reopened_authoring) ||
        sandbox3d_game_authoring_save(reopened_authoring, project_root) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_project_settings(
            reopened_authoring) ||
        !sandbox3d_test_files_equal(
            collision_scene_path,
            collision_scene_snapshot_path) ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(
            henka_settings_get_string(manifest, "startup_scene", ""),
            collision_relative_path) != 0)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(reopened_authoring);
    reopened_authoring = NULL;
    henka_scene_destroy(reopened_scene);
    reopened_scene = NULL;
    if (sandbox3d_game_authoring_open_project(
            project_root, &reopened_scene, &reopened_authoring) !=
            HENKA_SUCCESS ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(reopened_authoring),
            collision_relative_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(reopened_authoring) != 1U)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    if (blocked_root_file != NULL)
    {
        (void)fclose(blocked_root_file);
    }
    (void)remove(blocked_project_root);
    sandbox3d_game_authoring_destroy(reopened_authoring);
    henka_scene_destroy(reopened_scene);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    henka_settings_destroy(manifest);
    henka_scene_document_destroy(collision_document);
    if (root_created)
    {
        (void)remove(first_scene_path);
        (void)remove(second_scene_path);
        (void)remove(collision_scene_path);
        (void)remove(collision_scene_snapshot_path);
        (void)remove(manifest_path);
        if (sandbox3d_test_remove_directory(project_root) != 0)
        {
            success = false;
            fprintf(stderr, "startup-scene test fixture cleanup failed\n");
        }
    }
    return success;
}

static bool test_large_game_authoring_inventory(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene* scene=NULL;sandbox3d_game_authoring* owner=NULL;
    bool pass=false;henka_entity last=HENKA_INVALID_ENTITY;
    char root[128],scene_path[160],manifest_path[160];
    (void)snprintf(root,sizeof(root),"build/test_tmp/dynamic-authoring-%ld",(long)sandbox3d_test_process_id());
    if(sandbox3d_test_make_directory(root)!=0)return false;
    (void)snprintf(scene_path,sizeof(scene_path),"%s/large.hscene",root);
    (void)snprintf(manifest_path,sizeof(manifest_path),"%s/henka.project",root);
#define LARGE_CHECK(x) do{if(!(x)){fprintf(stderr,"Large native authoring inventory line %d: %s\n",__LINE__,#x);goto done;}}while(0)
    LARGE_CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    LARGE_CHECK(sandbox3d_game_authoring_create(scene,"large.hscene",&owner)==HENKA_SUCCESS);
    for(unsigned i=0U;i<1100U;++i)
    {
        henka_scene_document_id id=0;
        last=henka_scene_create_entity_named(scene,"Capacity witness");
        LARGE_CHECK(last!=HENKA_INVALID_ENTITY);
        henka_transform t=henka_transform_identity();t.position.x=(float)i*.01f;
        LARGE_CHECK(henka_scene_set_entity_transform(scene,last,t)==HENKA_SUCCESS);
        if(i==0U)
        {
            bool registered=false;
            for(size_t budget=0;budget<10U;++budget)
            {
                henka_memory_test_fail_after(budget);
                const henka_result r=sandbox3d_game_authoring_register_entity(owner,last,&id);
                henka_memory_test_disable_failures();
                if(r==HENKA_SUCCESS){registered=true;break;}
                LARGE_CHECK(r==HENKA_ERROR_OUT_OF_MEMORY&&id==HENKA_INVALID_SCENE_DOCUMENT_ID);
            }
            LARGE_CHECK(registered&&id==1U);
        }
        else LARGE_CHECK(sandbox3d_game_authoring_register_entity(owner,last,&id)==HENKA_SUCCESS&&id==i+1U);
    }
    LARGE_CHECK(sandbox3d_game_authoring_save(owner,root)==HENKA_SUCCESS);
    LARGE_CHECK(sandbox3d_game_authoring_load(owner,root)==HENKA_SUCCESS);
    LARGE_CHECK(sandbox3d_game_authoring_start_play(owner)==HENKA_SUCCESS);
    LARGE_CHECK(sandbox3d_game_authoring_tick_play(owner)==HENKA_SUCCESS);
    LARGE_CHECK(sandbox3d_game_authoring_stop_play(owner)==HENKA_SUCCESS);
    henka_scene_document_object object;henka_scene_document_id id=0;
    LARGE_CHECK(sandbox3d_game_authoring_get_object_for_entity(owner,last,&id,&object)==HENKA_SUCCESS);
    LARGE_CHECK(id==1100U&&object.transform.position.x==1099.f*.01f);
    pass=true;
done:
    sandbox3d_game_authoring_destroy(owner);henka_scene_destroy(scene);
    (void)remove(scene_path);(void)remove(manifest_path);(void)sandbox3d_test_remove_directory(root);
    return pass&&henka_memory_get_allocation_count()==baseline;
#undef LARGE_CHECK
}

int main(void)
{
    if(!test_native_audio_emitter_creation())return 1;
    if(!test_large_game_authoring_inventory())return 1;
    const char* relative_path = "build/test_tmp/game_authoring_slice.hscene";
    const char* audio_path = "build/test_tmp/game_authoring_audio.wav";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_audio_system* audio_system = NULL;
    henka_scene_document_object object;
    henka_scene_document_object restored;
    henka_scene_document* replacement_document = NULL;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id restored_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id duplicate_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_behavior_id behavior_id =
        HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID;
    henka_scene_document_behavior_id state_behavior_id =
        HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID;
    henka_scene_document_behavior behavior;
    henka_scene_document_behavior loaded_behavior;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_entity child_entity = HENKA_INVALID_ENTITY;
    henka_entity restored_parent = HENKA_INVALID_ENTITY;
    henka_camera camera;
    henka_interaction_desc interaction;
    henka_transform transform;
    henka_scene* play_scene;
    henka_script_state_value state_value;
    henka_script_source_diagnostic reload_diagnostic;
    bool state_present;
    henka_result save_result;
    henka_result detach_result;
    henka_result load_result;
    henka_result parent_result;
    int exit_code = 1;

    if (!test_scene_name_editor_draft_sync())
    {
        fprintf(stderr, "scene name editor draft synchronization test failed\n");
        return 1;
    }
    if (!test_unsaved_scene_authoring_path())
    {
        fprintf(stderr, "unsaved scene authoring path test failed\n");
        return 1;
    }
    if (!test_scene_unsaved_change_authority())
    {
        fprintf(stderr, "scene unsaved-change authority test failed\n");
        return 1;
    }
    if (!test_close_save_stops_play_syncs_script_lock_and_refreshes_scene())
    {
        fprintf(stderr, "close-save Play lock and dirty-state regression failed\n");
        return 1;
    }
    if (!test_unsaved_scene_save_as_preserves_independent_files())
    {
        fprintf(stderr, "unsaved scene Save As regression failed\n");
        return 1;
    }
    if (!test_project_startup_scene_selection())
    {
        fprintf(stderr, "project startup-scene selection regression failed\n");
        return 1;
    }
    if (!test_open_scene_rehydrates_inline_material_shader())
    {
        fprintf(stderr, "Open Scene inline material shader restoration regression failed.\n");
        return 1;
    }
    if (!test_engine_backed_unsaved_scene_runs_user_data_script())
    {
        fprintf(stderr, "engine-backed unsaved-scene script-root test failed\n");
        return 1;
    }
    if (!test_invalid_project_manifest_keeps_editor_available())
    {
        fprintf(stderr,
            "invalid project manifest prevented authored-scene startup recovery\n");
        return 1;
    }
    if (!test_scene_name_rename_history_and_project_reopen())
    {
        fprintf(stderr, "scene name history and project reopen test failed\n");
        return 1;
    }
    if (!test_create_prefab_asset_from_authored_scene())
    {
        fprintf(stderr, "game authoring prefab creation test failed\n");
        return 1;
    }
    if (!test_instantiate_prefab_asset_enters_authoring_document())
    {
        fprintf(stderr, "game authoring prefab instantiation test failed\n");
        return 1;
    }
    if (!test_instantiate_prefab_asset_under_parent_enters_authoring_document())
    {
        fprintf(stderr, "game authoring prefab parent placement test failed\n");
        return 1;
    }
    if (!test_prefab_update_refreshes_instances())
    {
        fprintf(stderr, "game authoring prefab update test failed\n");
        return 1;
    }
    if (!test_destroy_prefab_instance_preserves_sibling())
    {
        fprintf(stderr, "game authoring prefab deletion test failed\n");
        return 1;
    }
    if (!test_registered_duplicate_enters_document())
    {
        fprintf(stderr, "game authoring duplicate registration test failed\n");
        return 1;
    }
    if (!test_persisted_prefab_materializes_through_authoring())
    {
        fprintf(stderr, "persisted prefab authoring materialization test failed\n");
        return 1;
    }
    if (!test_update_object_failure_is_transactional())
    {
        fprintf(stderr, "game authoring transaction test failed\n");
        return 1;
    }
    if (!test_load_failure_is_transactional())
    {
        fprintf(stderr, "game authoring load transaction test failed\n");
        return 1;
    }
    if (!test_load_allocation_failure_is_transactional())
    {
        fprintf(stderr, "game authoring allocation-failure load transaction test failed\n");
        return 1;
    }
    if (!test_inline_material_capture_is_complete())
    {
        fprintf(stderr, "inline material capture test failed\n");
        return 1;
    }
    if (!test_renderer_enablement_capture_is_complete())
    {
        fprintf(stderr, "renderer enablement capture test failed\n");
        return 1;
    }
    if (!test_scene_environment_save_load_is_complete())
    {
        fprintf(stderr, "scene environment save/load test failed\n");
        return 1;
    }
    if (!test_scene_render_settings_save_load_is_complete())
    {
        fprintf(stderr, "scene render settings save/load test failed\n");
        return 1;
    }
    if (!test_scene_render_resources_save_load_is_complete())
    {
        fprintf(stderr, "scene render resources save/load test failed\n");
        return 1;
    }
    if (!test_material_asset_capture_authority_boundary())
    {
        fprintf(stderr, "material asset capture authority boundary test failed\n");
        return 1;
    }
    if (!test_manager_material_asset_persists_by_identity(false) ||
        !test_manager_material_asset_persists_by_identity(true))
    {
        fprintf(stderr, "manager material identity persistence test failed\n");
        return 1;
    }
    if (!test_manager_material_instance_persists_by_identity(false, false) ||
        !test_manager_material_instance_persists_by_identity(true, false) ||
        !test_manager_material_instance_persists_by_identity(true, true))
    {
        fprintf(stderr, "manager material instance persistence test failed\n");
        return 1;
    }
    if (!test_prefab_material_override_persists_through_authoring())
    {
        fprintf(stderr, "prefab material authoring persistence test failed\n");
        return 1;
    }
    if (!test_unpack_prefab_instance_persists_as_ordinary_objects())
    {
        fprintf(stderr, "prefab durable unpack persistence test failed\n");
        return 1;
    }
    if (!test_prefab_apply_revert_participates_in_history())
    {
        fprintf(stderr, "prefab apply/revert history test failed\n");
        return 1;
    }

    play_scene = NULL;

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        16.0f / 9.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(scene, "Game Authoring Object")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        henka_scene_set_entity_interaction(
            scene,
            entity,
            &(henka_interaction_desc){true, 4.0f, "Use object"}) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(scene, relative_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(authoring, entity, &object_id) != HENKA_SUCCESS ||
        object_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &restored_id, &object) != HENKA_SUCCESS ||
        restored_id != object_id || !object.interaction.enabled ||
        object.interaction.max_distance != 4.0f)
    {
        fprintf(stderr, "game authoring test failed during setup\n");
        goto cleanup;
    }

    behavior = henka_scene_document_behavior_default();
    behavior.language = HENKA_SCRIPT_LANGUAGE_HENKASCRIPT;
    (void)snprintf(
        behavior.asset_path,
        sizeof(behavior.asset_path),
        "%s",
        "tests/fixtures/scripts/mixed.hks");
    if (sandbox3d_game_authoring_add_behavior_for_entity(
            authoring, entity, &behavior, &behavior_id) != HENKA_SUCCESS ||
        behavior_id == HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID ||
        sandbox3d_game_authoring_get_behavior_count_for_entity(authoring, entity) != 1U ||
        sandbox3d_game_authoring_get_behavior_for_entity(
            authoring, entity, behavior_id, &loaded_behavior) != HENKA_SUCCESS ||
        loaded_behavior.language != HENKA_SCRIPT_LANGUAGE_HENKASCRIPT ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &restored_id, &object) != HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring test failed during behavior authoring\n");
        goto cleanup;
    }

    {
        henka_scene_document_behavior state_behavior =
            henka_scene_document_behavior_default();
        state_behavior.language = HENKA_SCRIPT_LANGUAGE_HENKASCRIPT;
        (void)snprintf(
            state_behavior.asset_path,
            sizeof(state_behavior.asset_path),
            "%s",
            "tests/fixtures/scripts/state_mutator.hks");
        if (sandbox3d_game_authoring_add_behavior_for_entity(
                authoring,
                entity,
                &state_behavior,
                &state_behavior_id) != HENKA_SUCCESS ||
            state_behavior_id == HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID ||
            sandbox3d_game_authoring_get_behavior_count_for_entity(authoring, entity) != 2U)
        {
            fprintf(stderr, "game authoring test failed during state behavior authoring\n");
            goto cleanup;
        }
        if (sandbox3d_game_authoring_get_object_for_entity(
                authoring, entity, &restored_id, &object) != HENKA_SUCCESS)
        {
            fprintf(stderr, "game authoring test failed refreshing authored object\n");
            goto cleanup;
        }
    }

    object.physics.enabled = true;
    object.physics.body_type = HENKA_PHYSICS_BODY_DYNAMIC;
    object.physics.shape = HENKA_PHYSICS_SHAPE_BOX;
    object.physics.collider_offset = (henka_vec3){0.125f, -0.25f, 0.375f};
    object.physics.sphere_radius = 0.5f;
    object.physics.box_half_extents = (henka_vec3){0.75f, 1.25f, 0.5f};
    object.physics.is_trigger = true;
    object.physics.mass = 2.5f;
    object.physics.material.restitution = 0.7f;
    object.physics.material.static_friction = 0.8f;
    object.physics.material.dynamic_friction = 0.6f;
    object.physics.material.linear_damping = 0.15f;
    object.physics.material.angular_damping = 0.2f;
    object.physics.layer = 4U;
    object.physics.mask = UINT32_C(0x12);
    object.audio.enabled = true;
    object.audio.looping = true;
    object.audio.spatial = true;
    object.audio.streaming = true;
    object.audio.bus = HENKA_AUDIO_BUS_AMBIENCE;
    object.audio.gain = 0.65f;
    object.audio.pitch = 1.25f;
    object.audio.min_distance = 2.0f;
    object.audio.max_distance = 48.0f;
    (void)snprintf(object.audio.clip_path, sizeof(object.audio.clip_path), "%s", audio_path);
    if (sandbox3d_game_authoring_update_object_for_entity(authoring, entity, &object) != HENKA_SUCCESS ||
        !test_write_audio_fixture(audio_path) ||
        sandbox3d_game_authoring_save(authoring, ".") != HENKA_SUCCESS ||
        sandbox3d_game_authoring_set_script_state_value(
            authoring,
            (henka_script_state_identity){object_id, 10U},
            3U,
            (henka_script_state_value){
                HENKA_SCRIPT_STATE_VALUE_I32, {.i32 = 77}}) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save_play_state(authoring, ".") != HENKA_SUCCESS ||
        sandbox3d_game_authoring_set_script_state_value(
            authoring,
            (henka_script_state_identity){object_id, 10U},
            3U,
            (henka_script_state_value){
                HENKA_SCRIPT_STATE_VALUE_I32, {.i32 = 99}}) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_load_play_state(authoring, ".") != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_script_state_value(
            authoring,
            (henka_script_state_identity){object_id, 10U},
            3U,
            &state_value,
            &state_present) != HENKA_SUCCESS ||
        !state_present || state_value.type != HENKA_SCRIPT_STATE_VALUE_I32 ||
        state_value.as.i32 != 77 ||
        henka_scene_set_entity_interaction(
            scene,
            entity,
            &(henka_interaction_desc){false, 0.0f, "Changed"}) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(authoring, ".") != HENKA_SUCCESS ||
        henka_scene_get_entity_interaction(scene, entity, &interaction) != HENKA_SUCCESS ||
        !interaction.enabled || interaction.max_distance != 4.0f ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &restored_id, &restored) != HENKA_SUCCESS ||
        !restored.audio.enabled || !restored.audio.looping ||
        !restored.audio.spatial || !restored.audio.streaming ||
        restored.audio.bus != HENKA_AUDIO_BUS_AMBIENCE ||
        fabsf(restored.audio.gain - 0.65f) > 0.0001f ||
        fabsf(restored.audio.pitch - 1.25f) > 0.0001f ||
        fabsf(restored.audio.min_distance - 2.0f) > 0.0001f ||
        fabsf(restored.audio.max_distance - 48.0f) > 0.0001f ||
        strcmp(restored.audio.clip_path, audio_path) != 0)
    {
        fprintf(stderr, "game authoring test failed during save/load\n");
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_behavior_count_for_entity(authoring, entity) != 2U ||
        sandbox3d_game_authoring_get_behavior_for_entity(
            authoring, entity, behavior_id, &loaded_behavior) != HENKA_SUCCESS ||
        strcmp(loaded_behavior.asset_path, behavior.asset_path) != 0)
    {
        fprintf(stderr, "game authoring test failed during behavior persistence\n");
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &restored_id, &restored) != HENKA_SUCCESS ||
        restored_id != object_id || !restored.physics.enabled ||
        restored.physics.body_type != HENKA_PHYSICS_BODY_DYNAMIC ||
        restored.physics.shape != HENKA_PHYSICS_SHAPE_BOX ||
        fabsf(restored.physics.collider_offset.x - 0.125f) > 0.0001f ||
        fabsf(restored.physics.collider_offset.y + 0.25f) > 0.0001f ||
        fabsf(restored.physics.collider_offset.z - 0.375f) > 0.0001f ||
        fabsf(restored.physics.box_half_extents.x - 0.75f) > 0.0001f ||
        fabsf(restored.physics.box_half_extents.y - 1.25f) > 0.0001f ||
        fabsf(restored.physics.box_half_extents.z - 0.5f) > 0.0001f ||
        !restored.physics.is_trigger ||
        fabsf(restored.physics.mass - 2.5f) > 0.0001f ||
        fabsf(restored.physics.material.restitution - 0.7f) > 0.0001f ||
        fabsf(restored.physics.material.static_friction - 0.8f) > 0.0001f ||
        fabsf(restored.physics.material.dynamic_friction - 0.6f) > 0.0001f ||
        fabsf(restored.physics.material.linear_damping - 0.15f) > 0.0001f ||
        fabsf(restored.physics.material.angular_damping - 0.2f) > 0.0001f ||
        restored.physics.layer != 4U ||
        restored.physics.mask != UINT32_C(0x12) ||
        !restored.interaction.enabled)
    {
        fprintf(stderr, "game authoring test failed during authored-object verification\n");
        goto cleanup;
    }
    {
        henka_scene_document_object invalid_audio = restored;
        invalid_audio.audio.gain = NAN;
        if (sandbox3d_game_authoring_update_object_for_entity(
                authoring,
                entity,
                &invalid_audio) != HENKA_ERROR_INVALID_ARGUMENT ||
            sandbox3d_game_authoring_get_object_for_entity(
                authoring, entity, &restored_id, &restored) != HENKA_SUCCESS ||
            fabsf(restored.audio.gain - 0.65f) > 0.0001f ||
            restored.audio.bus != HENKA_AUDIO_BUS_AMBIENCE)
        {
            fprintf(stderr, "game authoring test failed during invalid Audio edit retention\n");
            goto cleanup;
        }
    }

    if (henka_scene_document_create(&replacement_document) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    restored.id = UINT64_C(5000);
    if (henka_scene_document_add_object(
            replacement_document,
            &restored,
            &restored_id) != HENKA_SUCCESS ||
        restored_id != UINT64_C(5000) ||
        henka_scene_document_save_file(
            replacement_document,
            ".",
            relative_path) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(authoring, ".") != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &restored_id, &restored) != HENKA_SUCCESS ||
            restored_id != object_id ||
            strcmp(restored.name, "Game Authoring Object") != 0)
    {
        fprintf(stderr, "game authoring test failed during persistent-ID remap\n");
        goto cleanup;
    }
    henka_scene_document_destroy(replacement_document);
    replacement_document = NULL;

    if (henka_scene_document_create(&replacement_document) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        henka_scene_document_object unrelated =
            henka_scene_document_object_default();
        unrelated.id = UINT64_C(7000);
        (void)snprintf(
            unrelated.name,
            sizeof(unrelated.name),
            "%s",
            "Unrelated persisted object");
        if (henka_scene_document_add_object(
                replacement_document,
                &unrelated,
                &duplicate_id) != HENKA_SUCCESS ||
            duplicate_id != unrelated.id ||
            henka_scene_document_save_file(
                replacement_document,
                ".",
                relative_path) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_load(authoring, ".") != HENKA_ERROR_INVALID_ARGUMENT ||
            sandbox3d_game_authoring_get_object_for_entity(
                authoring, entity, &restored_id, &restored) != HENKA_SUCCESS ||
            restored_id != object_id ||
            strcmp(restored.name, "Game Authoring Object") != 0)
        {
            fprintf(
                stderr,
                "game authoring test failed during missing-object retention\n");
            goto cleanup;
        }
    }
    henka_scene_document_destroy(replacement_document);
    replacement_document = NULL;

    if (henka_scene_document_create(&replacement_document) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        henka_scene_document_object duplicate = restored;
        restored.id = UINT64_C(6000);
        duplicate.id = UINT64_C(6001);
        duplicate.behavior_count = 0U;
        if (henka_scene_document_add_object(
                replacement_document,
                &restored,
                &restored_id) != HENKA_SUCCESS ||
            henka_scene_document_add_object(
                replacement_document,
                &duplicate,
                &duplicate_id) != HENKA_SUCCESS ||
            henka_scene_document_save_file(
                replacement_document,
                ".",
                relative_path) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_load(authoring, ".") == HENKA_SUCCESS ||
            sandbox3d_game_authoring_get_object_for_entity(
                authoring, entity, &restored_id, &restored) != HENKA_SUCCESS ||
            restored_id != object_id)
        {
            fprintf(stderr, "game authoring test failed during multi-object rejection\n");
            goto cleanup;
        }
    }
    henka_scene_document_remove_object(replacement_document, duplicate_id);
    if (henka_scene_document_save_file(
            replacement_document,
            ".",
            relative_path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    henka_scene_document_destroy(replacement_document);
    replacement_document = NULL;

    {
        FILE* invalid_file = fopen(relative_path, "wb");
        int invalid_write_ok = invalid_file != NULL;
        if (invalid_write_ok && fputs("not an HSCN document", invalid_file) == EOF)
        {
            invalid_write_ok = 0;
        }
        if (invalid_file != NULL)
        {
            if (fclose(invalid_file) != 0)
            {
                invalid_write_ok = 0;
            }
            invalid_file = NULL;
        }
        if (!invalid_write_ok ||
            sandbox3d_game_authoring_load(authoring, ".") == HENKA_SUCCESS ||
            henka_scene_get_entity_interaction(scene, entity, &interaction) != HENKA_SUCCESS ||
            !interaction.enabled || interaction.max_distance != 4.0f ||
            sandbox3d_game_authoring_get_object_for_entity(
                authoring, entity, &restored_id, &restored) != HENKA_SUCCESS ||
            restored_id != object_id || !restored.interaction.enabled)
        {
            if (invalid_file != NULL)
            {
                fclose(invalid_file);
            }
            fprintf(stderr, "game authoring test failed during malformed-load retention\n");
            goto cleanup;
        }
    }

    transform = restored.transform;
    if (sandbox3d_game_authoring_start_play(authoring) != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_get_play_scene(authoring) != NULL ||
        henka_audio_system_create(&(henka_audio_system_config){0U}, &audio_system) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_set_audio_system(authoring, audio_system) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_play_scene(authoring) != NULL ||
        sandbox3d_game_authoring_start_play(authoring) != HENKA_SUCCESS ||
        (play_scene = sandbox3d_game_authoring_get_play_scene(authoring)) == NULL ||
        play_scene == scene ||
        henka_audio_system_get_active_voice_count(audio_system) != 1U ||
        !sandbox3d_game_authoring_is_play_locked(authoring) ||
        sandbox3d_game_authoring_set_audio_system(authoring, NULL) != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_pause_play(authoring) != HENKA_SUCCESS ||
        !sandbox3d_game_authoring_is_play_locked(authoring) ||
        sandbox3d_game_authoring_save(authoring, ".") != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_load(authoring, ".") != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_save_play_state(authoring, ".") != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_load_play_state(authoring, ".") != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_set_script_state_value(
            authoring,
            (henka_script_state_identity){object_id, 10U},
            3U,
            (henka_script_state_value){
                HENKA_SCRIPT_STATE_VALUE_I32, {.i32 = 101}}) != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_get_script_state_value(
            authoring,
            (henka_script_state_identity){object_id, 10U},
            3U,
            &state_value,
            &state_present) != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_reload_behavior_for_entity(
            authoring, entity, behavior_id, &reload_diagnostic) != HENKA_SUCCESS ||
        reload_diagnostic.result != HENKA_SUCCESS ||
        reload_diagnostic.message[0] != '\0' ||
        sandbox3d_game_authoring_update_object_for_entity(authoring, entity, &restored) != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_game_authoring_resume_play(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_tick_play(authoring) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(play_scene, entity, &restored.transform) != HENKA_SUCCESS ||
        restored.transform.position.y >= transform.position.y ||
        henka_scene_get_entity_transform(scene, entity, &restored.transform) != HENKA_SUCCESS ||
        restored.transform.position.y != transform.position.y ||
        henka_scene_set_entity_visible(play_scene, entity, false) != HENKA_SUCCESS ||
        henka_scene_is_entity_visible(scene, entity) == false ||
        sandbox3d_game_authoring_stop_play(authoring) != HENKA_SUCCESS ||
        henka_audio_system_get_active_voice_count(audio_system) != 0U ||
        sandbox3d_game_authoring_set_audio_system(authoring, NULL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        sandbox3d_game_authoring_get_play_scene(authoring) != NULL ||
        henka_scene_get_entity_transform(scene, entity, &restored.transform) != HENKA_SUCCESS ||
        restored.transform.position.y != transform.position.y)
    {
        fprintf(stderr, "game authoring test failed during Play lifecycle\n");
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_script_state_value(
            authoring,
            (henka_script_state_identity){restored_id, state_behavior_id},
            80U,
            &state_value,
            &state_present) != HENKA_SUCCESS ||
        state_present)
    {
        fprintf(
            stderr,
            "game authoring test failed: Play state leaked (present=%d type=%d value=%d)\n",
            state_present ? 1 : 0,
            (int)state_value.type,
            state_value.type == HENKA_SCRIPT_STATE_VALUE_I32 ? state_value.as.i32 : 0);
        goto cleanup;
    }
    if (sandbox3d_game_authoring_save_play_state(authoring, ".") != HENKA_SUCCESS ||
        sandbox3d_game_authoring_load_play_state(authoring, ".") != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_script_state_value(
            authoring,
            (henka_script_state_identity){restored_id, state_behavior_id},
            80U,
            &state_value,
            &state_present) != HENKA_SUCCESS ||
        !state_present || state_value.type != HENKA_SCRIPT_STATE_VALUE_I32 ||
        state_value.as.i32 != 7)
    {
        fprintf(
            stderr,
            "game authoring test failed: explicit Play state save/load (present=%d type=%d value=%d)\n",
            state_present ? 1 : 0,
            (int)state_value.type,
            state_value.type == HENKA_SCRIPT_STATE_VALUE_I32 ? state_value.as.i32 : 0);
        goto cleanup;
    }
    if (sandbox3d_game_authoring_reload_behavior_for_entity(
            authoring, entity, behavior_id, &reload_diagnostic) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        reload_diagnostic.result != HENKA_ERROR_INVALID_ARGUMENT ||
        reload_diagnostic.message[0] == '\0')
    {
        fprintf(stderr, "game authoring test failed stopped reload rejection\n");
        goto cleanup;
    }

    {
        char template_path[512];
        FILE* template_file = NULL;
        int template_path_length;
        (void)remove(
            "build/test_tmp/game_authoring_scripts/scripts/behavior_5000_3.lua");
        if (sandbox3d_game_authoring_attach_script_template(
                authoring,
                "build/test_tmp/game_authoring_scripts",
                entity,
                HENKA_SCRIPT_LANGUAGE_LUA) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_get_behavior_count_for_entity(authoring, entity) != 3U ||
            sandbox3d_game_authoring_get_behavior_at_for_entity(
                authoring, entity, 2U, &loaded_behavior) != HENKA_SUCCESS ||
            loaded_behavior.language != HENKA_SCRIPT_LANGUAGE_LUA ||
            loaded_behavior.asset_path[0] == '\0')
        {
            fprintf(stderr, "game authoring test failed during script template attachment\n");
            goto cleanup;
        }
        template_path_length = snprintf(
            template_path,
            sizeof(template_path),
            "%s/%s",
            "build/test_tmp/game_authoring_scripts",
            loaded_behavior.asset_path);
        if (template_path_length < 0 ||
            (size_t)template_path_length >= sizeof(template_path) ||
#if defined(_MSC_VER)
            fopen_s(&template_file, template_path, "rb") != 0 ||
#else
            (template_file = fopen(template_path, "rb")) == NULL ||
#endif
            template_file == NULL)
        {
            fprintf(stderr, "game authoring test failed opening generated script template\n");
            goto cleanup;
        }
        if (fclose(template_file) != 0 || remove(template_path) != 0)
        {
            fprintf(stderr, "game authoring test failed during script template cleanup\n");
            goto cleanup;
        }
    }
    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &object_id, &object) != HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring test failed refreshing parent identity\n");
        goto cleanup;
    }
    child_entity = henka_scene_create_entity_named(scene, "Game Authoring Child");
    if (child_entity == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_transform(
            scene,
            child_entity,
            (henka_transform){{8.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(
            scene,
            child_entity,
            entity,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, child_entity, &child_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child_entity, &restored_id, &restored) != HENKA_SUCCESS ||
        restored_id != child_id ||
        restored.parent_id != object_id)
    {
        fprintf(stderr, "game authoring test failed during hierarchy setup\n");
        goto cleanup;
    }
    restored.parent_id = object_id;
    if (sandbox3d_game_authoring_update_object_for_entity(
            authoring, child_entity, &restored) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            scene, child_entity, &restored_parent) != HENKA_SUCCESS ||
        restored_parent != entity)
    {
        fprintf(stderr, "game authoring test failed during hierarchy update\n");
        goto cleanup;
    }
    save_result = sandbox3d_game_authoring_save(authoring, ".");
    detach_result = henka_scene_set_entity_parent(
        scene,
        child_entity,
        HENKA_INVALID_ENTITY,
        HENKA_SCENE_PARENT_KEEP_WORLD);
    load_result = sandbox3d_game_authoring_load(authoring, ".");
    parent_result = henka_scene_get_entity_parent(
        scene, child_entity, &restored_parent);
    if (save_result != HENKA_SUCCESS ||
        detach_result != HENKA_SUCCESS ||
        load_result != HENKA_SUCCESS ||
        parent_result != HENKA_SUCCESS ||
        restored_parent != entity)
    {
        fprintf(
            stderr,
            "game authoring test failed during hierarchy reload (save=%d detach=%d load=%d parent=%d restored=%llu expected=%llu)\n",
            (int)save_result,
            (int)detach_result,
            (int)load_result,
            (int)parent_result,
            (unsigned long long)restored_parent,
            (unsigned long long)entity);
        goto cleanup;
    }
    exit_code = 0;

cleanup:
    henka_scene_document_destroy(replacement_document);
    sandbox3d_game_authoring_destroy(authoring);
    henka_audio_system_destroy(audio_system);
    henka_scene_destroy(scene);
    (void)remove(audio_path);
    (void)remove("henka.project");
    return exit_code;
}

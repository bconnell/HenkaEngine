#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#if defined(_WIN32)
#include <direct.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <henka/core.h>
#include <henka/dialogue_asset.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include <henka/authoring_modeling.h>
#include <henka/camera.h>
#include <henka/engine.h>
#include <henka/mesh.h>
#include <henka/persistence.h>
#include <henka/scene.h>
#include <henka/assets.h>

#include "../examples/sandbox3d/game_authoring.h"
#include "../examples/sandbox3d/project_save_transaction.h"

/* Match the Windows fixture's checked open contract on both platforms. */
static int test_open_file(FILE** file, const char* path, const char* mode)
{
#if defined(_WIN32)
    return fopen_s(file, path, mode);
#else
    *file = fopen(path, mode);
    return *file == NULL ? (errno != 0 ? errno : EIO) : 0;
#endif
}

static int test_float_close(float left, float right)
{
    const float difference = left - right;
    return difference < 0.0001f && difference > -0.0001f;
}

#if defined(_WIN32)
static int test_transform_close(
    const henka_transform* left,
    const henka_transform* right)
{
    return left != NULL && right != NULL &&
        test_float_close(left->position.x, right->position.x) &&
        test_float_close(left->position.y, right->position.y) &&
        test_float_close(left->position.z, right->position.z) &&
        test_float_close(left->rotation.x, right->rotation.x) &&
        test_float_close(left->rotation.y, right->rotation.y) &&
        test_float_close(left->rotation.z, right->rotation.z) &&
        test_float_close(left->rotation.w, right->rotation.w) &&
        test_float_close(left->scale.x, right->scale.x) &&
        test_float_close(left->scale.y, right->scale.y) &&
        test_float_close(left->scale.z, right->scale.z);
}

#endif

static int test_write_file(const char* path, const char* contents)
{
    FILE* file = NULL;
    int close_result;
    if (test_open_file(&file, path, "wb") != 0 || file == NULL)
    {
        return 0;
    }
    if (fputs(contents, file) == EOF)
    {
        fclose(file);
        return 0;
    }
    close_result = fclose(file);
    if (close_result != 0)
    {
        return 0;
    }
    return 1;
}

static int test_file_exists(const char* path)
{
    FILE* file = NULL;
    if (path == NULL || test_open_file(&file, path, "rb") != 0 || file == NULL)
    {
        return 0;
    }
    fclose(file);
    return 1;
}

static int test_file_matches_text(const char* path, const char* expected)
{
    char observed[128] = {0};
    FILE* file = NULL;
    const size_t expected_length = expected == NULL ? 0U : strlen(expected);
    size_t read_length;
    if (path == NULL || expected == NULL ||
        expected_length >= sizeof(observed) ||
        test_open_file(&file, path, "rb") != 0 || file == NULL)
    {
        return 0;
    }
    read_length = fread(observed, 1U, sizeof(observed), file);
    fclose(file);
    return read_length == expected_length &&
        memcmp(observed, expected, expected_length) == 0;
}

#if defined(_WIN32)
static int test_path_to_wide(
    const char* path,
    UINT code_page,
    DWORD flags,
    wchar_t* out_path,
    size_t out_capacity)
{
    int required;
    if (path == NULL || out_path == NULL || out_capacity == 0U ||
        out_capacity > (size_t)INT_MAX)
    {
        return 0;
    }
    required = MultiByteToWideChar(
        code_page, flags, path, -1, NULL, 0);
    if (required <= 0 || (size_t)required > out_capacity)
    {
        return 0;
    }
    return MultiByteToWideChar(
        code_page, flags, path, -1, out_path, required) == required;
}

static int test_create_directory_link(
    const char* link_path,
    const char* target_path)
{
    wchar_t wide_link[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    wchar_t wide_target[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    if (!test_path_to_wide(
            link_path, CP_UTF8, MB_ERR_INVALID_CHARS,
            wide_link, sizeof(wide_link) / sizeof(wide_link[0])) ||
        !test_path_to_wide(
            target_path, CP_UTF8, MB_ERR_INVALID_CHARS,
            wide_target, sizeof(wide_target) / sizeof(wide_target[0])))
    {
        return -1;
    }
    if (CreateSymbolicLinkW(wide_link, wide_target, 0x1U | 0x2U) != 0)
    {
        return 1;
    }
    {
        const DWORD error = GetLastError();
        return error == ERROR_PRIVILEGE_NOT_HELD ||
                error == ERROR_ACCESS_DENIED
        ? 0
        : -1;
    }
}

static int test_write_file_wide(
    const wchar_t* path,
    const char* contents)
{
    HANDLE file;
    DWORD written = 0U;
    const size_t content_length = contents == NULL ? 0U : strlen(contents);
    int success;
    if (path == NULL || contents == NULL || content_length > (size_t)MAXDWORD)
    {
        return 0;
    }
    file = CreateFileW(
        path, GENERIC_WRITE, 0, NULL, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    success = WriteFile(
        file, contents, (DWORD)content_length, &written, NULL) != 0 &&
        written == (DWORD)content_length;
    if (CloseHandle(file) == 0)
    {
        success = 0;
    }
    return success;
}

static int test_file_exists_wide(const wchar_t* path)
{
    const DWORD attributes = path != NULL
        ? GetFileAttributesW(path)
        : INVALID_FILE_ATTRIBUTES;
    return attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0U;
}

static int test_file_matches_text_wide(
    const wchar_t* path,
    const char* expected)
{
    char observed[128] = {0};
    LARGE_INTEGER file_size;
    HANDLE file;
    DWORD read_length = 0U;
    const size_t expected_length = expected == NULL ? 0U : strlen(expected);
    int matches;
    if (path == NULL || expected == NULL ||
        expected_length >= sizeof(observed))
    {
        return 0;
    }
    file = CreateFileW(
        path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    matches = GetFileSizeEx(file, &file_size) != 0 &&
        file_size.QuadPart == (LONGLONG)expected_length &&
        ReadFile(
            file, observed, (DWORD)expected_length, &read_length, NULL) != 0 &&
        read_length == (DWORD)expected_length &&
        memcmp(observed, expected, expected_length) == 0;
    if (CloseHandle(file) == 0)
    {
        matches = 0;
    }
    return matches;
}
#endif

static int test_copy_file(const char* source_path, const char* destination_path)
{
    unsigned char buffer[4096];
    FILE* source = NULL;
    FILE* destination = NULL;
    int success = 0;

    if (source_path == NULL || destination_path == NULL ||
        test_open_file(&source, source_path, "rb") != 0 || source == NULL ||
        test_open_file(&destination, destination_path, "wb") != 0 ||
        destination == NULL)
    {
        goto cleanup;
    }

    for (;;)
    {
        const size_t read_count = fread(buffer, 1U, sizeof(buffer), source);
        if (read_count > 0U &&
            fwrite(buffer, 1U, read_count, destination) != read_count)
        {
            goto cleanup;
        }
        if (read_count < sizeof(buffer))
        {
            if (ferror(source))
            {
                goto cleanup;
            }
            break;
        }
    }

    success = 1;

cleanup:
    if (source != NULL && fclose(source) != 0)
    {
        success = 0;
    }
    if (destination != NULL && fclose(destination) != 0)
    {
        success = 0;
    }
    return success;
}

static int test_files_equal(const char* left_path, const char* right_path)
{
    unsigned char left_buffer[4096];
    unsigned char right_buffer[4096];
    FILE* left = NULL;
    FILE* right = NULL;
    int equal = 0;

    if (left_path == NULL || right_path == NULL ||
        test_open_file(&left, left_path, "rb") != 0 || left == NULL ||
        test_open_file(&right, right_path, "rb") != 0 || right == NULL)
    {
        goto cleanup;
    }

    for (;;)
    {
        const size_t left_count = fread(
            left_buffer, 1U, sizeof(left_buffer), left);
        const size_t right_count = fread(
            right_buffer, 1U, sizeof(right_buffer), right);
        if (left_count != right_count ||
            memcmp(left_buffer, right_buffer, left_count) != 0)
        {
            goto cleanup;
        }
        if (left_count < sizeof(left_buffer))
        {
            equal = !ferror(left) && !ferror(right) &&
                feof(left) && feof(right);
            break;
        }
    }

cleanup:
    if (left != NULL) fclose(left);
    if (right != NULL) fclose(right);
    return equal;
}

static int test_ensure_directory(const char* path)
{
    int result;
    if (path == NULL || path[0] == '\0')
    {
        return 0;
    }
#if defined(_WIN32)
    result = _mkdir(path);
#else
    result = mkdir(path, 0700);
#endif
    return result == 0 || errno == EEXIST;
}

static int test_create_directory(const char* path)
{
    int result;
    if (path == NULL || path[0] == '\0')
    {
        return 0;
    }
#if defined(_WIN32)
    result = _mkdir(path);
#else
    result = mkdir(path, 0700);
#endif
    return result == 0;
}

static int test_remove_directory(const char* path)
{
    int result;
    if (path == NULL || path[0] == '\0')
    {
        return 0;
    }
#if defined(_WIN32)
    result = _rmdir(path);
#else
    result = rmdir(path);
#endif
    return result == 0 || errno == ENOENT;
}

#if defined(_WIN32)
static int test_directory_has_no_prefixed_entries(
    const char* directory,
    const char* prefix)
{
    char search_path[1024];
    WIN32_FIND_DATAA entry;
    HANDLE search;
    const size_t prefix_length = prefix == NULL ? 0U : strlen(prefix);
    const int written = directory == NULL || prefix_length == 0U
        ? -1
        : snprintf(search_path, sizeof(search_path), "%s\\*", directory);
    int clean = 1;

    if (written < 0 || (size_t)written >= sizeof(search_path))
    {
        return 0;
    }
    search = FindFirstFileA(search_path, &entry);
    if (search == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    do
    {
        if (strncmp(entry.cFileName, prefix, prefix_length) == 0)
        {
            clean = 0;
            break;
        }
    } while (FindNextFileA(search, &entry));
    if (clean && GetLastError() != ERROR_NO_MORE_FILES)
    {
        clean = 0;
    }
    FindClose(search);
    return clean;
}

static int test_scene_move_temporary_files_are_cleaned(
    const char* project_root,
    const char* scenes_directory)
{
    char manifest_stage_path[1024];
    char manifest_stage_temp_path[1024];
    int stage_written;
    int temporary_written;

    if (project_root == NULL || scenes_directory == NULL)
    {
        return 0;
    }
    stage_written = snprintf(
        manifest_stage_path, sizeof(manifest_stage_path),
        "%s\\.henka-save", project_root);
    temporary_written = snprintf(
        manifest_stage_temp_path, sizeof(manifest_stage_temp_path),
        "%s\\.henka-save.henka-tmp", project_root);
    if (stage_written < 0 ||
        (size_t)stage_written >= sizeof(manifest_stage_path) ||
        temporary_written < 0 ||
        (size_t)temporary_written >= sizeof(manifest_stage_temp_path))
    {
        return 0;
    }
    return !test_file_exists(manifest_stage_path) &&
        !test_file_exists(manifest_stage_temp_path) &&
        test_directory_has_no_prefixed_entries(
            scenes_directory, "henka_save_scene_") &&
        test_directory_has_no_prefixed_entries(
            scenes_directory, "henka_save_backup_");
}
#endif

static int test_project_reopen_materializes_asset(void)
{
    const char* project_root = "build/test_tmp/project_asset_reopen_root";
    const char* scene_path = "asset_scene.hscene";
    const char* asset_path = "build/test_tmp/project_asset_reopen_root/triangle.obj";
    const char* manifest_path =
        "build/test_tmp/project_asset_reopen_root/henka.project";
    const char* scene_file_path =
        "build/test_tmp/project_asset_reopen_root/asset_scene.hscene";
    const char* obj_source =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n";
    henka_scene* source_scene = NULL;
    henka_scene* reopened_scene = NULL;
    sandbox3d_game_authoring* source_authoring = NULL;
    sandbox3d_game_authoring* reopened_authoring = NULL;
    henka_engine* engine = NULL;
    henka_asset_manager* assets = NULL;
    henka_engine_config config = {0};
    henka_camera camera;
    henka_entity source_entity = HENKA_INVALID_ENTITY;
    henka_entity reopened_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id reopened_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_mesh* reopened_mesh = NULL;
    henka_result open_result = HENKA_ERROR_UNKNOWN;
    henka_result entity_result = HENKA_ERROR_UNKNOWN;
    henka_result object_result = HENKA_ERROR_UNKNOWN;
    henka_result mesh_result = HENKA_ERROR_UNKNOWN;
    int success = 0;

    if (!test_ensure_directory("build/test_tmp")) goto cleanup;
    if (!test_ensure_directory(project_root)) goto cleanup;
    if (!test_write_file(asset_path, obj_source)) goto cleanup;
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&source_scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(source_scene, &camera) != HENKA_SUCCESS) goto cleanup;
    source_entity = henka_scene_create_entity_named(
        source_scene, "Imported Project Triangle");
    if (source_entity == HENKA_INVALID_ENTITY) goto cleanup;
    if (sandbox3d_game_authoring_create(
            source_scene, scene_path, &source_authoring) != HENKA_SUCCESS) goto cleanup;
    if (sandbox3d_game_authoring_register_entity(
            source_authoring, source_entity, &document_id) != HENKA_SUCCESS) goto cleanup;
    if (sandbox3d_game_authoring_get_object_for_entity(
            source_authoring, source_entity, &document_id, &object) != HENKA_SUCCESS) goto cleanup;
    {
        object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
        object.source.asset_kind = HENKA_SCENE_DOCUMENT_ASSET_MESH;
        (void)snprintf(
            object.source.path,
            sizeof(object.source.path),
            "%s",
            "triangle.obj");
        if (sandbox3d_game_authoring_update_object_for_entity(
                source_authoring, source_entity, &object) != HENKA_SUCCESS) goto cleanup;
    }
    if (sandbox3d_game_authoring_save(source_authoring, project_root) !=
        HENKA_SUCCESS) goto cleanup;
    sandbox3d_game_authoring_destroy(source_authoring);
    source_authoring = NULL;
    henka_scene_destroy(source_scene);
    source_scene = NULL;

    if (sandbox3d_game_authoring_open_project(
            project_root,
            &reopened_scene,
            &reopened_authoring) == HENKA_SUCCESS ||
        reopened_scene != NULL || reopened_authoring != NULL)
    {
        goto cleanup;
    }

    config.application_name = "Henka Project Asset Reopen Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS) goto cleanup;
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL) goto cleanup;
    open_result = sandbox3d_game_authoring_open_project_with_assets(
            project_root,
            assets,
            &reopened_scene,
            &reopened_authoring);
    if (open_result == HENKA_SUCCESS && reopened_scene != NULL &&
        reopened_authoring != NULL &&
        henka_scene_get_entity_count(reopened_scene) == 1U)
    {
        entity_result = sandbox3d_game_authoring_get_entity_for_document_id(
            reopened_authoring, document_id, &reopened_entity);
    }
    if (entity_result == HENKA_SUCCESS)
    {
        object_result = sandbox3d_game_authoring_get_object_for_entity(
            reopened_authoring, reopened_entity, &reopened_id, &object);
    }
    if (object_result == HENKA_SUCCESS)
    {
        mesh_result = henka_scene_get_entity_mesh(
            reopened_scene, reopened_entity, &reopened_mesh);
    }
    if (open_result != HENKA_SUCCESS || reopened_scene == NULL ||
        reopened_authoring == NULL ||
        henka_scene_get_entity_count(reopened_scene) != 1U ||
        entity_result != HENKA_SUCCESS || object_result != HENKA_SUCCESS ||
        reopened_id != document_id ||
        strcmp(object.source.path, "triangle.obj") != 0 ||
        mesh_result != HENKA_SUCCESS || reopened_mesh == NULL)
    {
        goto cleanup;
    }
    success = 1;

cleanup:
    sandbox3d_game_authoring_destroy(reopened_authoring);
    sandbox3d_game_authoring_destroy(source_authoring);
    henka_scene_destroy(reopened_scene);
    henka_scene_destroy(source_scene);
    henka_engine_destroy(engine);
    (void)remove(asset_path);
    (void)remove(manifest_path);
    (void)remove(scene_file_path);
    (void)remove(project_root);
    return success;
}

static int test_project_reopen_materializes_primitives(void)
{
    const char* project_root = "build/test_tmp/project_primitive_render_reopen_root";
    const char* scene_path = "primitive_scene.hscene";
    const char* manifest_path =
        "build/test_tmp/project_primitive_render_reopen_root/henka.project";
    const char* scene_file_path =
        "build/test_tmp/project_primitive_render_reopen_root/primitive_scene.hscene";
    const char* shader_directory = "build/test_tmp/project_primitive_render_reopen_root/assets/shaders";
    const char* assets_directory = "build/test_tmp/project_primitive_render_reopen_root/assets";
    const char* vertex_path = "build/test_tmp/project_primitive_render_reopen_root/assets/shaders/basic_lit.vert";
    const char* fragment_path = "build/test_tmp/project_primitive_render_reopen_root/assets/shaders/basic_lit.frag";
    const char* scene_snapshot = "build/test_tmp/project_primitive_render_reopen_root/scene.snapshot";
    const char* manifest_snapshot = "build/test_tmp/project_primitive_render_reopen_root/manifest.snapshot";
    const char* names[3] = {"Project Box", "Project Sphere", "Project Plane"};
    const henka_scene_document_source_kind source_kind[3] = {
        HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE,
        HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE,
        HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE};
    const henka_scene_document_primitive_kind primitive_kind[3] = {
        HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX,
        HENKA_SCENE_DOCUMENT_PRIMITIVE_SPHERE,
        HENKA_SCENE_DOCUMENT_PRIMITIVE_PLANE};
    const henka_vec3 dimensions[3] = {
        {2.0f, 3.0f, 4.0f},
        {2.0f, 2.0f, 2.0f},
        {8.0f, 1.0f, 6.0f}};
    henka_scene* source_scene = NULL;
    henka_scene* reopened_scene = NULL;
    sandbox3d_game_authoring* source_authoring = NULL;
    sandbox3d_game_authoring* reopened_authoring = NULL;
    henka_engine* engine = NULL;
    henka_engine_config config = {0};
    henka_camera camera;
    henka_entity source_entities[3] = {
        HENKA_INVALID_ENTITY, HENKA_INVALID_ENTITY, HENKA_INVALID_ENTITY};
    henka_entity reopened_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_ids[3] = {
        HENKA_INVALID_SCENE_DOCUMENT_ID,
        HENKA_INVALID_SCENE_DOCUMENT_ID,
        HENKA_INVALID_SCENE_DOCUMENT_ID};
    henka_scene_document_id reopened_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_mesh* mesh = NULL;
    henka_material material = henka_material_default();
    size_t index;
    int success = 0;

    /* This fixture owns only a newly created directory. Do not remove any
     * pre-existing source or shader bytes from an interrupted run. */
    if (!test_ensure_directory("build/test_tmp") ||
        !test_create_directory(project_root)) return 0;
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&source_scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(source_scene, &camera) != HENKA_SUCCESS) goto cleanup;
    if (sandbox3d_game_authoring_create(
            source_scene, scene_path, &source_authoring) != HENKA_SUCCESS) goto cleanup;
    for (index = 0U; index < 3U; ++index)
    {
        source_entities[index] = henka_scene_create_entity_named(
            source_scene, names[index]);
        if (source_entities[index] == HENKA_INVALID_ENTITY ||
            sandbox3d_game_authoring_register_entity(
                source_authoring,
                source_entities[index],
                &document_ids[index]) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_get_object_for_entity(
                source_authoring,
                source_entities[index],
                &document_ids[index],
                &object) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        object.source.kind = source_kind[index];
        object.source.primitive = primitive_kind[index];
        object.source.primitive_dimensions = dimensions[index];
        if (sandbox3d_game_authoring_update_object_for_entity(
                source_authoring,
                source_entities[index],
                &object) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (sandbox3d_game_authoring_save(source_authoring, project_root) !=
        HENKA_SUCCESS) goto cleanup;
    sandbox3d_game_authoring_destroy(source_authoring);
    source_authoring = NULL;
    henka_scene_destroy(source_scene);
    source_scene = NULL;

    config.application_name = "Henka Project Primitive Reopen Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = project_root;
    /* This fixture intentionally selects a custom asset root, not the
     * installed engine asset directory. A renderer-enabled native object
     * cannot silently open invisible when its required shader is absent.
     * Preserve the existing project bytes and fail without publishing a
     * scene; then stage the same real shader that the product packages. */
    if (test_file_exists(vertex_path) || test_file_exists(fragment_path) ||
        !test_copy_file(scene_file_path, scene_snapshot) ||
        !test_copy_file(manifest_path, manifest_snapshot) ||
        henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_open_project_with_engine(
            project_root, engine, &reopened_scene, &reopened_authoring) == HENKA_SUCCESS ||
        reopened_scene != NULL || reopened_authoring != NULL ||
        !test_files_equal(scene_file_path, scene_snapshot) ||
        !test_files_equal(manifest_path, manifest_snapshot) ||
        !test_ensure_directory(assets_directory) ||
        !test_ensure_directory(shader_directory) ||
        !test_copy_file("assets/shaders/basic_lit.vert", vertex_path) ||
        !test_copy_file("assets/shaders/basic_lit.frag", fragment_path))
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_open_project_with_engine(
            project_root,
            engine,
            &reopened_scene,
            &reopened_authoring) != HENKA_SUCCESS ||
        reopened_scene == NULL || reopened_authoring == NULL ||
        henka_scene_get_entity_count(reopened_scene) != 3U)
    {
        goto cleanup;
    }
    for (index = 0U; index < 3U; ++index)
    {
        if (sandbox3d_game_authoring_get_entity_for_document_id(
                reopened_authoring,
                document_ids[index],
                &reopened_entity) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_get_object_for_entity(
                reopened_authoring,
                reopened_entity,
                &reopened_id,
                &object) != HENKA_SUCCESS ||
            reopened_id != document_ids[index] ||
            object.source.kind != source_kind[index] ||
            object.source.primitive != primitive_kind[index] ||
            object.source.primitive_dimensions.x != dimensions[index].x ||
            object.source.primitive_dimensions.y != dimensions[index].y ||
            object.source.primitive_dimensions.z != dimensions[index].z ||
            henka_scene_get_entity_mesh(
                reopened_scene,
                reopened_entity,
                &mesh) != HENKA_SUCCESS ||
            mesh == NULL ||
            henka_scene_get_entity_material(reopened_scene, reopened_entity, &material) != HENKA_SUCCESS ||
            material.shader == NULL || object.renderer.material_override || object.renderer.material_path[0] != '\0')
        {
            goto cleanup;
        }
    }
    if (!test_files_equal(scene_file_path, scene_snapshot) ||
        !test_files_equal(manifest_path, manifest_snapshot)) goto cleanup;
    success = 1;

cleanup:
    sandbox3d_game_authoring_destroy(reopened_authoring);
    sandbox3d_game_authoring_destroy(source_authoring);
    henka_scene_destroy(reopened_scene);
    henka_scene_destroy(source_scene);
    henka_engine_destroy(engine);
    (void)remove(manifest_path);
    (void)remove(scene_file_path);
    (void)remove(scene_snapshot);
    (void)remove(manifest_snapshot);
    (void)remove(vertex_path);
    (void)remove(fragment_path);
    (void)test_remove_directory(shader_directory);
    (void)test_remove_directory(assets_directory);
    (void)test_remove_directory(project_root);
    return success;
}

static int test_project_reopen_materializes_authoring_mesh(void)
{
    const char* project_root = "build/test_tmp/project_authoring_mesh_reopen_root";
    const char* scene_path = "authoring_mesh_scene.hscene";
    const char* source_path =
        "build/test_tmp/project_authoring_mesh_reopen_root/authored_source.hams";
    const char* manifest_path =
        "build/test_tmp/project_authoring_mesh_reopen_root/henka.project";
    const char* scene_file_path =
        "build/test_tmp/project_authoring_mesh_reopen_root/authoring_mesh_scene.hscene";
    henka_authoring_mesh* source_mesh = NULL;
    henka_authoring_mesh* replacement_mesh = NULL;
    henka_scene* source_scene = NULL;
    henka_scene* reopened_scene = NULL;
    henka_scene* continued_scene = NULL;
    sandbox3d_game_authoring* source_authoring = NULL;
    sandbox3d_game_authoring* reopened_authoring = NULL;
    sandbox3d_game_authoring* continued_authoring = NULL;
    henka_engine* engine = NULL;
    henka_engine_config config = {0};
    henka_authoring_mesh_desc description = henka_authoring_mesh_desc_default();
    henka_camera camera;
    henka_entity source_entity = HENKA_INVALID_ENTITY;
    henka_entity reopened_entity = HENKA_INVALID_ENTITY;
    henka_entity continued_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id reopened_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id continued_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_scene_document_object continued_object;
    henka_mesh* reopened_mesh = NULL;
    henka_mesh* reloaded_mesh = NULL;
    henka_mesh* continued_mesh = NULL;
    henka_authoring_mesh_counts counts;
    int success = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_ensure_directory(project_root)) goto cleanup;
    if (henka_authoring_mesh_create_box(
            &description,
            2.0f,
            3.0f,
            4.0f,
            &source_mesh) != HENKA_SUCCESS ||
        source_mesh == NULL ||
        henka_authoring_mesh_save_file(source_mesh, source_path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(source_mesh);
    if (counts.vertices == 0U || counts.faces == 0U) goto cleanup;
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&source_scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(source_scene, &camera) != HENKA_SUCCESS) goto cleanup;
    source_entity = henka_scene_create_entity_named(
        source_scene, "Persisted Authoring Mesh");
    if (source_entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            source_scene, scene_path, &source_authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            source_authoring, source_entity, &document_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            source_authoring, source_entity, &document_id, &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    object.source.path[0] = '\0';
    (void)snprintf(
        object.source.path,
        sizeof(object.source.path),
        "%s",
        "authored_source.hams");
    if (sandbox3d_game_authoring_update_object_for_entity(
            source_authoring, source_entity, &object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(source_authoring, project_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(source_authoring);
    source_authoring = NULL;
    henka_scene_destroy(source_scene);
    source_scene = NULL;
    henka_authoring_mesh_destroy(source_mesh);
    source_mesh = NULL;

    config.application_name = "Henka Project Authoring Mesh Reopen Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_open_project_with_engine(
            project_root,
            engine,
            &reopened_scene,
            &reopened_authoring) != HENKA_SUCCESS ||
        reopened_scene == NULL || reopened_authoring == NULL ||
        henka_scene_get_entity_count(reopened_scene) != 1U ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            reopened_authoring, document_id, &reopened_entity) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            reopened_authoring, reopened_entity, &reopened_id, &object) != HENKA_SUCCESS ||
        reopened_id != document_id ||
        object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        strcmp(object.source.path, "authored_source.hams") != 0 ||
        henka_scene_get_entity_mesh(
            reopened_scene, reopened_entity, &reopened_mesh) != HENKA_SUCCESS ||
        reopened_mesh == NULL)
    {
        goto cleanup;
    }

    if (henka_authoring_mesh_create_box(
            &description,
            6.0f,
            7.0f,
            8.0f,
            &replacement_mesh) != HENKA_SUCCESS ||
        replacement_mesh == NULL ||
        henka_authoring_mesh_save_file(replacement_mesh, source_path) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(replacement_mesh);
    replacement_mesh = NULL;
    if (sandbox3d_game_authoring_load(reopened_authoring, project_root) !=
            HENKA_SUCCESS ||
        henka_scene_get_entity_mesh(
            reopened_scene, reopened_entity, &reloaded_mesh) != HENKA_SUCCESS ||
        reloaded_mesh == NULL ||
        reloaded_mesh == reopened_mesh)
    {
        goto cleanup;
    }
    {
        henka_mesh* stable_mesh = reloaded_mesh;
        const uint64_t stable_render_revision =
            henka_scene_get_render_revision(reopened_scene);
        const bool wrote_invalid_source =
            test_write_file(source_path, "not a valid HAMS file\n");
        const henka_result failed_reload_result = wrote_invalid_source
            ? sandbox3d_game_authoring_load(reopened_authoring, project_root)
            : HENKA_ERROR_UNKNOWN;
        const henka_result failed_mesh_result = henka_scene_get_entity_mesh(
            reopened_scene, reopened_entity, &reloaded_mesh);
        const uint64_t failed_render_revision =
            henka_scene_get_render_revision(reopened_scene);
        if (!wrote_invalid_source || failed_reload_result == HENKA_SUCCESS ||
            failed_mesh_result != HENKA_SUCCESS || reloaded_mesh == NULL ||
            reloaded_mesh != stable_mesh ||
            failed_render_revision != stable_render_revision)
        {
            goto cleanup;
        }
    }

    if (henka_authoring_mesh_create_box(
            &description,
            6.0f,
            7.0f,
            8.0f,
            &replacement_mesh) != HENKA_SUCCESS ||
        replacement_mesh == NULL ||
        henka_authoring_mesh_save_file(replacement_mesh, source_path) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(replacement_mesh);
    replacement_mesh = NULL;

    object.transform.position.x = 4.5f;
    (void)snprintf(
        object.name,
        sizeof(object.name),
        "%s",
        "Continued Persisted Authoring Mesh");
    if (sandbox3d_game_authoring_update_object_for_entity(
            reopened_authoring,
            reopened_entity,
            &object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(reopened_authoring, project_root) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(reopened_authoring);
    reopened_authoring = NULL;
    henka_scene_destroy(reopened_scene);
    reopened_scene = NULL;
    henka_engine_destroy(engine);
    engine = NULL;

    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_open_project_with_engine(
            project_root,
            engine,
            &continued_scene,
            &continued_authoring) != HENKA_SUCCESS ||
        continued_scene == NULL || continued_authoring == NULL ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            continued_authoring,
            document_id,
            &continued_entity) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            continued_authoring,
            continued_entity,
            &continued_id,
            &continued_object) != HENKA_SUCCESS ||
        continued_id != document_id ||
        strcmp(continued_object.name, "Continued Persisted Authoring Mesh") != 0 ||
        !test_float_close(continued_object.transform.position.x, 4.5f) ||
        continued_object.source.kind !=
            HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        strcmp(continued_object.source.path, "authored_source.hams") != 0 ||
        henka_scene_get_entity_mesh(
            continued_scene,
            continued_entity,
            &continued_mesh) != HENKA_SUCCESS ||
        continued_mesh == NULL)
    {
        goto cleanup;
    }
    success = 1;

cleanup:
    sandbox3d_game_authoring_destroy(continued_authoring);
    sandbox3d_game_authoring_destroy(reopened_authoring);
    sandbox3d_game_authoring_destroy(source_authoring);
    henka_scene_destroy(reopened_scene);
    henka_scene_destroy(source_scene);
    henka_authoring_mesh_destroy(source_mesh);
    henka_authoring_mesh_destroy(replacement_mesh);
    henka_engine_destroy(engine);
    (void)remove(source_path);
    (void)remove(manifest_path);
    (void)remove(scene_file_path);
    (void)remove(project_root);
    return success;
}

static int test_project_load_materializes_authoring_mesh_with_engine_context(void)
{
    const char* project_root =
        "build/test_tmp/project_authoring_mesh_load_context_root";
    const char* scene_path = "authoring_mesh_scene.hscene";
    const char* source_path =
        "build/test_tmp/project_authoring_mesh_load_context_root/authored_source.hams";
    const char* manifest_path =
        "build/test_tmp/project_authoring_mesh_load_context_root/henka.project";
    const char* scene_file_path =
        "build/test_tmp/project_authoring_mesh_load_context_root/authoring_mesh_scene.hscene";
    henka_authoring_mesh* source_mesh = NULL;
    henka_scene* source_scene = NULL;
    henka_scene* runtime_scene = NULL;
    sandbox3d_game_authoring* source_authoring = NULL;
    sandbox3d_game_authoring* runtime_authoring = NULL;
    henka_engine* engine = NULL;
    henka_engine_config config = {0};
    henka_authoring_mesh_desc description = henka_authoring_mesh_desc_default();
    henka_entity source_entity = HENKA_INVALID_ENTITY;
    henka_entity runtime_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id source_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id runtime_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_mesh* runtime_mesh = NULL;
    henka_camera camera;
    int success = 0;

    (void)remove(source_path);
    (void)remove(manifest_path);
    (void)remove(scene_file_path);
    (void)test_remove_directory(project_root);
    if (!test_ensure_directory("build/test_tmp") ||
        !test_ensure_directory(project_root) ||
        henka_authoring_mesh_create_box(
            &description,
            2.0f,
            3.0f,
            4.0f,
            &source_mesh) != HENKA_SUCCESS ||
        source_mesh == NULL ||
        henka_authoring_mesh_save_file(source_mesh, source_path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&source_scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(source_scene, &camera) != HENKA_SUCCESS ||
        (source_entity = henka_scene_create_entity_named(
            source_scene, "Persisted Startup Mesh")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            source_scene, scene_path, &source_authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            source_authoring, source_entity, &source_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            source_authoring, source_entity, &source_id, &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(
        object.source.path,
        sizeof(object.source.path),
        "%s",
        "authored_source.hams");
    if (sandbox3d_game_authoring_update_object_for_entity(
            source_authoring, source_entity, &object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(source_authoring, project_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(source_authoring);
    source_authoring = NULL;
    henka_scene_destroy(source_scene);
    source_scene = NULL;
    henka_authoring_mesh_destroy(source_mesh);
    source_mesh = NULL;

    config.application_name = "Henka Project Load Context Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_scene_create(&runtime_scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(runtime_scene, &camera) != HENKA_SUCCESS ||
        (runtime_entity = henka_scene_create_entity_named(
            runtime_scene, "Runtime Startup Entity")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create_with_engine(
            runtime_scene,
            scene_path,
            engine,
            &runtime_authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            runtime_authoring, runtime_entity, &runtime_id) != HENKA_SUCCESS ||
        runtime_id != source_id ||
        sandbox3d_game_authoring_load(runtime_authoring, project_root) !=
            HENKA_SUCCESS ||
        henka_scene_get_entity_mesh(runtime_scene, runtime_entity, &runtime_mesh) !=
            HENKA_SUCCESS ||
        runtime_mesh == NULL ||
        sandbox3d_game_authoring_get_object_for_entity(
            runtime_authoring, runtime_entity, &runtime_id, &object) != HENKA_SUCCESS ||
        strcmp(object.name, "Persisted Startup Mesh") != 0)
    {
        goto cleanup;
    }
    success = 1;

cleanup:
    sandbox3d_game_authoring_destroy(runtime_authoring);
    sandbox3d_game_authoring_destroy(source_authoring);
    henka_scene_destroy(runtime_scene);
    henka_scene_destroy(source_scene);
    henka_authoring_mesh_destroy(source_mesh);
    henka_engine_destroy(engine);
    (void)remove(source_path);
    (void)remove(manifest_path);
    (void)remove(scene_file_path);
    (void)remove(project_root);
    return success;
}

static int test_project_scene_move_preserves_authoring_state(void)
{
    const char* project_root = "build/test_tmp/project_scene_move_root";
    const char* scenes_directory =
        "build/test_tmp/project_scene_move_root/Scenes";
    const char* archive_directory =
        "build/test_tmp/project_scene_move_root/Archive";
    const char* source_relative_path = "Scenes/entry.hscene";
    const char* active_relative_path = "Scenes/active.hscene";
    const char* moved_inactive_relative_path = "Archive/entry.hscene";
    const char* moved_active_relative_path = "Scenes/gameplay.hscene";
    const char* occupied_relative_path = "Scenes/occupied.hscene";
    const char* source_path =
        "build/test_tmp/project_scene_move_root/Scenes/entry.hscene";
    const char* active_path =
        "build/test_tmp/project_scene_move_root/Scenes/active.hscene";
    const char* moved_inactive_path =
        "build/test_tmp/project_scene_move_root/Archive/entry.hscene";
    const char* moved_active_path =
        "build/test_tmp/project_scene_move_root/Scenes/gameplay.hscene";
    const char* occupied_path =
        "build/test_tmp/project_scene_move_root/Scenes/occupied.hscene";
    const char* manifest_path =
        "build/test_tmp/project_scene_move_root/henka.project";
    const char* occupied_contents = "preserve existing destination\n";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_settings* manifest = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_camera camera;
    henka_transform changed_transform = henka_transform_identity();
    henka_transform loaded_transform = henka_transform_identity();
    bool has_unsaved_changes = false;
    char startup_scene[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES] = {0};
    int success = 0;
    int fixture_owned = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_create_directory(project_root))
    {
        fprintf(stderr, "scene move test fixture root is unavailable or already owned\n");
        goto cleanup;
    }
    fixture_owned = 1;
    if (!test_create_directory(scenes_directory) ||
        !test_create_directory(archive_directory))
    {
        goto cleanup;
    }

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 1.0f, 0.1f, 100.0f);
    changed_transform.position.x = 8.5f;
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(scene, "Move Test Object")) ==
            HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            scene, source_relative_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save_as(
            authoring, project_root, active_relative_path) != HENKA_SUCCESS ||
        !test_file_exists(source_path) || !test_file_exists(active_path))
    {
        fprintf(stderr, "scene move test setup did not create both scenes\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_move_scene(
            authoring,
            project_root,
            source_relative_path,
            moved_inactive_relative_path) != HENKA_SUCCESS ||
        test_file_exists(source_path) || !test_file_exists(moved_inactive_path) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            active_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, active_relative_path) != 0)
    {
        fprintf(stderr, "moving an inactive scene changed active/startup state\n");
        goto cleanup;
    }

    if (henka_scene_set_entity_transform(scene, entity, changed_transform) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        !test_write_file(occupied_path, occupied_contents))
    {
        fprintf(stderr, "scene move test could not prepare dirty state\n");
        goto cleanup;
    }
    if (sandbox3d_game_authoring_set_startup_scene(
            authoring, project_root, moved_inactive_relative_path) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_move_scene(
            authoring,
            project_root,
            active_relative_path,
            occupied_relative_path) == HENKA_SUCCESS ||
        sandbox3d_game_authoring_move_scene(
            authoring,
            project_root,
            active_relative_path,
            "../outside.hscene") == HENKA_SUCCESS ||
        !test_file_exists(active_path) ||
        !test_file_matches_text(occupied_path, occupied_contents) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            active_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes)
    {
        fprintf(stderr, "rejected scene move changed files or authoring state\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_move_scene(
            authoring,
            project_root,
            active_relative_path,
            moved_active_relative_path) != HENKA_SUCCESS ||
        test_file_exists(active_path) || !test_file_exists(moved_active_path) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            moved_active_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, moved_inactive_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        henka_settings_create(&manifest) != HENKA_SUCCESS ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(henka_settings_get_string(manifest, "startup_scene", ""),
            moved_active_relative_path) != 0)
    {
        fprintf(stderr, "active scene move failed to preserve draft or update persisted startup path\n");
        goto cleanup;
    }
    henka_settings_destroy(manifest);
    manifest = NULL;
    if (
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        has_unsaved_changes ||
        sandbox3d_game_authoring_reload(authoring, project_root) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, entity, &loaded_transform) !=
            HENKA_SUCCESS ||
        !test_float_close(loaded_transform.position.x, changed_transform.position.x))
    {
        fprintf(stderr, "moved active scene did not save and reload correctly\n");
        goto cleanup;
    }
    if (henka_settings_create(&manifest) != HENKA_SUCCESS ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(henka_settings_get_string(manifest, "startup_scene", ""),
            moved_inactive_relative_path) != 0)
    {
        fprintf(stderr, "project startup scene did not follow the move\n");
        goto cleanup;
    }

    success = 1;

cleanup:
    henka_settings_destroy(manifest);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    if (fixture_owned)
    {
        (void)remove(source_path);
        (void)remove(active_path);
        (void)remove(moved_inactive_path);
        (void)remove(moved_active_path);
        (void)remove(occupied_path);
        (void)remove(manifest_path);
        (void)test_remove_directory(scenes_directory);
        (void)test_remove_directory(archive_directory);
        (void)test_remove_directory(project_root);
    }
    return success;
}

static int test_project_scene_move_matches_windows_path_identity(void)
{
#if defined(_WIN32)
    const char* project_root =
        "build/test_tmp/project_scene_move_windows_identity_root";
    const char* scenes_directory =
        "build/test_tmp/project_scene_move_windows_identity_root/Scenes";
    const char* archive_directory =
        "build/test_tmp/project_scene_move_windows_identity_root/Archive";
    const char* saved_relative_path = "Scenes\\entry.hscene";
    const char* catalog_relative_path = "scenes/ENTRY.hscene";
    const char* moved_relative_path = "Archive/entry.hscene";
    const char* source_path =
        "build/test_tmp/project_scene_move_windows_identity_root/Scenes/entry.hscene";
    const char* moved_path =
        "build/test_tmp/project_scene_move_windows_identity_root/Archive/entry.hscene";
    const char* manifest_path =
        "build/test_tmp/project_scene_move_windows_identity_root/henka.project";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_settings* manifest = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity observed_entity = HENKA_INVALID_ENTITY;
    henka_camera camera;
    bool has_unsaved_changes = false;
    char startup_scene[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES] = {0};
    int success = 0;
    int fixture_owned = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_create_directory(project_root))
    {
        fprintf(stderr, "Windows path identity fixture root is unavailable or already owned\n");
        goto cleanup;
    }
    fixture_owned = 1;
    if (!test_create_directory(scenes_directory) ||
        !test_create_directory(archive_directory))
    {
        goto cleanup;
    }

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 1.0f, 0.1f, 100.0f);
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
            scene, "Windows Path Identity Object")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            scene, saved_relative_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        !test_file_exists(source_path) || !test_file_exists(manifest_path))
    {
        fprintf(stderr, "Windows path identity fixture setup failed\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_set_startup_scene(
            authoring, project_root, catalog_relative_path) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, saved_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_project_settings(authoring) ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        has_unsaved_changes)
    {
        fprintf(stderr, "equivalent Windows startup path was treated as a project edit\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_move_scene(
            authoring,
            project_root,
            saved_relative_path,
            catalog_relative_path) != HENKA_ERROR_INVALID_ARGUMENT ||
        !test_file_exists(source_path) || test_file_exists(moved_path) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            saved_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, saved_relative_path) != 0 ||
        henka_settings_create(&manifest) != HENKA_SUCCESS ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(henka_settings_get_string(
            manifest, "startup_scene", ""), saved_relative_path) != 0)
    {
        fprintf(stderr, "equivalent Windows paths were not rejected without mutation\n");
        goto cleanup;
    }
    henka_settings_destroy(manifest);
    manifest = NULL;

    if (sandbox3d_game_authoring_move_scene(
            authoring,
            project_root,
            catalog_relative_path,
            moved_relative_path) != HENKA_SUCCESS ||
        test_file_exists(source_path) || !test_file_exists(moved_path) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            moved_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, moved_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        has_unsaved_changes ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, document_id, &observed_entity) != HENKA_SUCCESS ||
        observed_entity != entity ||
        henka_settings_create(&manifest) != HENKA_SUCCESS ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(henka_settings_get_string(
            manifest, "startup_scene", ""), moved_relative_path) != 0)
    {
        fprintf(stderr, "Move Scene did not reconcile slash/case-equivalent Windows paths\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_reload(authoring, project_root) != HENKA_SUCCESS ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            moved_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, moved_relative_path) != 0 ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, document_id, &observed_entity) != HENKA_SUCCESS ||
        observed_entity != entity)
    {
        fprintf(stderr, "moved Windows-path scene did not remain reloadable\n");
        goto cleanup;
    }

    success = 1;

cleanup:
    henka_settings_destroy(manifest);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    if (fixture_owned)
    {
        (void)remove(source_path);
        (void)remove(moved_path);
        (void)remove(manifest_path);
        (void)test_remove_directory(scenes_directory);
        (void)test_remove_directory(archive_directory);
        (void)test_remove_directory(project_root);
    }
    return success;
#else
    return 1;
#endif
}

static int test_scene_move_rolls_back_manifest_commit_failure(void)
{
#if defined(_WIN32)
    const char* project_root =
        "build/test_tmp/project_scene_move_manifest_failure_root";
    const char* scenes_directory =
        "build/test_tmp/project_scene_move_manifest_failure_root/Scenes";
    const char* source_relative_path = "Scenes/startup.hscene";
    const char* destination_relative_path = "startup-moved.hscene";
    const char* source_path =
        "build/test_tmp/project_scene_move_manifest_failure_root/Scenes/startup.hscene";
    const char* destination_path =
        "build/test_tmp/project_scene_move_manifest_failure_root/startup-moved.hscene";
    const char* manifest_path =
        "build/test_tmp/project_scene_move_manifest_failure_root/henka.project";
    const char* scene_snapshot_path =
        "build/test_tmp/project_scene_move_manifest_failure_root/scene.before";
    const char* manifest_snapshot_path =
        "build/test_tmp/project_scene_move_manifest_failure_root/manifest.before";
    const char* manifest_stage_path =
        "build/test_tmp/project_scene_move_manifest_failure_root/.henka-save";
    const char* manifest_stage_temp_path =
        "build/test_tmp/project_scene_move_manifest_failure_root/.henka-save.henka-tmp";
    const char* artifact_probe_path =
        "build/test_tmp/project_scene_move_manifest_failure_root/Scenes/henka_save_backup_probe";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_settings* manifest = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_entity observed_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_camera camera;
    henka_transform changed_transform = henka_transform_identity();
    henka_transform observed_transform = henka_transform_identity();
    HANDLE manifest_lock = INVALID_HANDLE_VALUE;
    henka_result move_result = HENKA_ERROR_UNKNOWN;
    bool has_unsaved_changes = false;
    char startup_scene[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES] = {0};
    int success = 0;
    int fixture_owned = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_create_directory(project_root))
    {
        fprintf(stderr, "scene move rollback fixture root is unavailable or already owned\n");
        goto cleanup;
    }
    fixture_owned = 1;
    if (!test_create_directory(scenes_directory))
    {
        goto cleanup;
    }

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 1.0f, 0.1f, 100.0f);
    changed_transform.position.x = 3.25f;
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
            scene, "Move Rollback Object")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            scene, source_relative_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        !test_file_exists(source_path) || !test_file_exists(manifest_path) ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, source_relative_path) != 0 ||
        !test_copy_file(source_path, scene_snapshot_path) ||
        !test_copy_file(manifest_path, manifest_snapshot_path) ||
        henka_scene_set_entity_transform(
            scene, entity, changed_transform) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes)
    {
        fprintf(stderr, "scene move rollback fixture setup failed\n");
        goto cleanup;
    }

    if (!test_write_file(artifact_probe_path, "owned temporary-artifact probe\n") ||
        test_scene_move_temporary_files_are_cleaned(
            project_root, scenes_directory) ||
        remove(artifact_probe_path) != 0 ||
        !test_scene_move_temporary_files_are_cleaned(
            project_root, scenes_directory))
    {
        fprintf(stderr, "scene move artifact regression did not detect its negative control\n");
        goto cleanup;
    }

    manifest_lock = CreateFileA(
        manifest_path,
        GENERIC_READ,
        FILE_SHARE_READ,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL);
    if (manifest_lock == INVALID_HANDLE_VALUE)
    {
        fprintf(stderr, "scene move rollback could not lock the manifest target\n");
        goto cleanup;
    }
    move_result = sandbox3d_game_authoring_move_scene(
        authoring,
        project_root,
        source_relative_path,
        destination_relative_path);
    CloseHandle(manifest_lock);
    manifest_lock = INVALID_HANDLE_VALUE;

    if (move_result != HENKA_ERROR_PLATFORM ||
        !test_file_exists(source_path) || test_file_exists(destination_path) ||
        !test_files_equal(scene_snapshot_path, source_path) ||
        !test_files_equal(manifest_snapshot_path, manifest_path) ||
        test_file_exists(manifest_stage_path) ||
        test_file_exists(manifest_stage_temp_path) ||
        !test_scene_move_temporary_files_are_cleaned(
            project_root, scenes_directory) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            source_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, source_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        henka_scene_get_entity_transform(
            scene, entity, &observed_transform) != HENKA_SUCCESS ||
        !test_transform_close(&observed_transform, &changed_transform) ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, document_id, &observed_entity) != HENKA_SUCCESS ||
        observed_entity != entity)
    {
        fprintf(stderr, "failed scene move did not restore files and authoring state atomically\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_move_scene(
            authoring,
            project_root,
            source_relative_path,
            destination_relative_path) != HENKA_SUCCESS ||
        test_file_exists(source_path) || !test_file_exists(destination_path) ||
        !test_files_equal(scene_snapshot_path, destination_path) ||
        !test_scene_move_temporary_files_are_cleaned(
            project_root, scenes_directory) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            destination_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, destination_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        henka_scene_get_entity_transform(
            scene, entity, &observed_transform) != HENKA_SUCCESS ||
        !test_transform_close(&observed_transform, &changed_transform) ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, document_id, &observed_entity) != HENKA_SUCCESS ||
        observed_entity != entity ||
        henka_settings_create(&manifest) != HENKA_SUCCESS ||
        henka_settings_load_file(manifest, manifest_path) != HENKA_SUCCESS ||
        strcmp(henka_settings_get_string(
            manifest, "startup_scene", ""), destination_relative_path) != 0)
    {
        fprintf(stderr, "scene move could not recover after manifest replacement became available\n");
        goto cleanup;
    }
    henka_settings_destroy(manifest);
    manifest = NULL;

    if (sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_reload(authoring, project_root) != HENKA_SUCCESS ||
        !test_scene_move_temporary_files_are_cleaned(
            project_root, scenes_directory) ||
        henka_scene_get_entity_transform(
            scene, entity, &observed_transform) != HENKA_SUCCESS ||
        !test_transform_close(&observed_transform, &changed_transform) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            destination_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, destination_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        has_unsaved_changes ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, document_id, &observed_entity) != HENKA_SUCCESS ||
        observed_entity != entity)
    {
        fprintf(stderr, "scene move retry did not save and reload the preserved edit\n");
        goto cleanup;
    }

    success = 1;

cleanup:
    if (manifest_lock != INVALID_HANDLE_VALUE)
    {
        CloseHandle(manifest_lock);
    }
    henka_settings_destroy(manifest);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    if (fixture_owned)
    {
        (void)remove(source_path);
        (void)remove(destination_path);
        (void)remove(manifest_path);
        (void)remove(scene_snapshot_path);
        (void)remove(manifest_snapshot_path);
        (void)remove(artifact_probe_path);
        (void)remove(manifest_stage_path);
        (void)remove(manifest_stage_temp_path);
        (void)test_remove_directory(scenes_directory);
        (void)test_remove_directory(project_root);
    }
    return success;
#else
    return 1;
#endif
}

static int test_save_rejects_manifest_failure_without_scene_mutation(void)
{
    const char* project_root =
        "build/test_tmp/project_save_manifest_failure_root";
    const char* scene_path = "save_failure.hscene";
    const char* scene_file_path =
        "build/test_tmp/project_save_manifest_failure_root/save_failure.hscene";
    const char* manifest_path =
        "build/test_tmp/project_save_manifest_failure_root/henka.project";
    const char* manifest_stage_blocker_path =
        "build/test_tmp/project_save_manifest_failure_root/.henka-save";
    const char* existing_scene_contents = "existing scene\n";
    const char* existing_manifest_contents = "existing manifest\n";
    const char* existing_stage_contents = "protected save stage\n";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_camera camera;
    henka_result save_result = HENKA_ERROR_UNKNOWN;
    FILE* scene_file = NULL;
    FILE* manifest_file = NULL;
    char observed_scene_contents[sizeof("existing scene\n")] = {0};
    char observed_manifest_contents[sizeof("existing manifest\n")] = {0};
    char observed_stage_contents[sizeof("protected save stage\n")] = {0};
    int success = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_ensure_directory(project_root))
    {
        goto cleanup;
    }
    (void)remove(scene_file_path);
    (void)remove(manifest_path);
    (void)test_remove_directory(manifest_path);
    (void)remove(manifest_stage_blocker_path);
    (void)test_remove_directory(manifest_stage_blocker_path);
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    if (!test_write_file(manifest_stage_blocker_path, existing_stage_contents) ||
        !test_write_file(scene_file_path, existing_scene_contents) ||
        !test_write_file(manifest_path, existing_manifest_contents) ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
            scene, "Manifest Failure Object")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            scene, scene_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    save_result = sandbox3d_game_authoring_save(authoring, project_root);
    if (save_result == HENKA_SUCCESS ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            scene_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 1U ||
        test_open_file(&scene_file, scene_file_path, "rb") != 0 ||
        scene_file == NULL ||
        fread(
            observed_scene_contents,
            1U,
            sizeof(observed_scene_contents) - 1U,
            scene_file) != sizeof(observed_scene_contents) - 1U ||
        memcmp(
            observed_scene_contents,
            existing_scene_contents,
            sizeof(observed_scene_contents) - 1U) != 0)
    {
        if (scene_file != NULL)
        {
            fclose(scene_file);
            scene_file = NULL;
        }
        goto cleanup;
    }
    fclose(scene_file);
    scene_file = NULL;
    if (test_open_file(&manifest_file, manifest_path, "rb") != 0 ||
        manifest_file == NULL ||
        fread(
            observed_manifest_contents,
            1U,
            sizeof(observed_manifest_contents) - 1U,
            manifest_file) != sizeof(observed_manifest_contents) - 1U ||
        memcmp(
            observed_manifest_contents,
            existing_manifest_contents,
            sizeof(observed_manifest_contents) - 1U) != 0)
    {
        goto cleanup;
    }
    fclose(manifest_file);
    manifest_file = NULL;
    if (test_open_file(&manifest_file, manifest_stage_blocker_path, "rb") != 0 ||
        manifest_file == NULL ||
        fread(
            observed_stage_contents,
            1U,
            sizeof(observed_stage_contents) - 1U,
            manifest_file) != sizeof(observed_stage_contents) - 1U ||
        memcmp(
            observed_stage_contents,
            existing_stage_contents,
            sizeof(observed_stage_contents) - 1U) != 0)
    {
        goto cleanup;
    }
    success = 1;

cleanup:
    if (scene_file != NULL)
    {
        fclose(scene_file);
    }
    if (manifest_file != NULL)
    {
        fclose(manifest_file);
    }
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove(scene_file_path);
    (void)remove(manifest_path);
    (void)remove(manifest_stage_blocker_path);
    (void)test_remove_directory(manifest_stage_blocker_path);
    return success;
}

static int test_save_rolls_back_scene_when_manifest_commit_fails(void)
{
#if defined(_WIN32)
    const char* project_root =
        "build/test_tmp/project_save_manifest_commit_failure_root";
    const char* scene_path = "rollback.hscene";
    const char* scene_file_path =
        "build/test_tmp/project_save_manifest_commit_failure_root/rollback.hscene";
    const char* manifest_path =
        "build/test_tmp/project_save_manifest_commit_failure_root/henka.project";
    const char* existing_scene_contents = "scene before commit\n";
    const char* existing_manifest_contents = "manifest before commit\n";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_camera camera;
    henka_result save_result = HENKA_ERROR_UNKNOWN;
    HANDLE manifest_lock = INVALID_HANDLE_VALUE;
    FILE* scene_file = NULL;
    FILE* manifest_file = NULL;
    char observed_scene_contents[sizeof("scene before commit\n")] = {0};
    char observed_manifest_contents[sizeof("manifest before commit\n")] = {0};
    int success = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_ensure_directory(project_root))
    {
        goto cleanup;
    }
    (void)remove(scene_file_path);
    (void)remove(manifest_path);
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    if (!test_write_file(scene_file_path, existing_scene_contents) ||
        !test_write_file(manifest_path, existing_manifest_contents) ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
            scene, "Manifest Commit Failure Object")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            scene, scene_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    manifest_lock = CreateFileA(
        manifest_path,
        GENERIC_READ,
        FILE_SHARE_READ,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL);
    if (manifest_lock == INVALID_HANDLE_VALUE)
    {
        goto cleanup;
    }
    save_result = sandbox3d_game_authoring_save(authoring, project_root);
    CloseHandle(manifest_lock);
    manifest_lock = INVALID_HANDLE_VALUE;
    if (save_result == HENKA_SUCCESS ||
        strcmp(
            sandbox3d_game_authoring_get_relative_path(authoring),
            scene_path) != 0 ||
        sandbox3d_game_authoring_get_object_count(authoring) != 1U ||
        test_open_file(&scene_file, scene_file_path, "rb") != 0 ||
        scene_file == NULL ||
        fread(
            observed_scene_contents,
            1U,
            sizeof(observed_scene_contents) - 1U,
            scene_file) != sizeof(observed_scene_contents) - 1U ||
        memcmp(
            observed_scene_contents,
            existing_scene_contents,
            sizeof(observed_scene_contents) - 1U) != 0)
    {
        goto cleanup;
    }
    fclose(scene_file);
    scene_file = NULL;
    if (test_open_file(&manifest_file, manifest_path, "rb") != 0 ||
        manifest_file == NULL ||
        fread(
            observed_manifest_contents,
            1U,
            sizeof(observed_manifest_contents) - 1U,
            manifest_file) != sizeof(observed_manifest_contents) - 1U ||
        memcmp(
            observed_manifest_contents,
            existing_manifest_contents,
            sizeof(observed_manifest_contents) - 1U) != 0)
    {
        goto cleanup;
    }
    success = 1;

cleanup:
    if (manifest_lock != INVALID_HANDLE_VALUE)
    {
        CloseHandle(manifest_lock);
    }
    if (scene_file != NULL) fclose(scene_file);
    if (manifest_file != NULL) fclose(manifest_file);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    (void)remove(scene_file_path);
    (void)remove(manifest_path);
    (void)test_remove_directory(project_root);
    return success;
#else
    return 1;
#endif
}

static int test_project_reopen_cycle(void)
{
    const char* project_root = "build/test_tmp/project_reopen_root";
    const char* relative_path = "authoritative.hscene";
    henka_scene* source_scene = NULL;
    henka_scene* reopened_scene = NULL;
    henka_scene* continued_scene = NULL;
    sandbox3d_game_authoring* source_authoring = NULL;
    sandbox3d_game_authoring* reopened_authoring = NULL;
    sandbox3d_game_authoring* continued_authoring = NULL;
    henka_entity source_entity = HENKA_INVALID_ENTITY;
    henka_entity reopened_entity = HENKA_INVALID_ENTITY;
    henka_entity continued_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id reopened_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id continued_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_scene_document_object continued_object;
    henka_transform transform = henka_transform_identity();
    henka_camera camera;
    henka_result open_result;
    int success = 0;

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    transform.position.x = 3.0f;
    if (henka_scene_create(&source_scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    source_entity = henka_scene_create_entity_named(
        source_scene, "Project Reopen Object");
    if (source_entity == HENKA_INVALID_ENTITY ||
        henka_scene_set_camera(source_scene, &camera) != HENKA_SUCCESS ||
        henka_scene_set_entity_transform(
            source_scene, source_entity, transform) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            source_scene, relative_path, &source_authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            source_authoring, source_entity, &object_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(source_authoring, project_root) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(source_authoring);
    source_authoring = NULL;
    henka_scene_destroy(source_scene);
    source_scene = NULL;

    open_result = sandbox3d_game_authoring_open_project(
        project_root, &reopened_scene, &reopened_authoring);
    if (open_result != HENKA_SUCCESS ||
        reopened_scene == NULL ||
        reopened_authoring == NULL ||
        henka_scene_get_entity_count(reopened_scene) != 1U ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            reopened_authoring, object_id, &reopened_entity) != HENKA_SUCCESS ||
        !henka_scene_is_entity_valid(reopened_scene, reopened_entity) ||
        sandbox3d_game_authoring_get_object_for_entity(
            reopened_authoring, reopened_entity, &reopened_id, &object) !=
            HENKA_SUCCESS ||
        reopened_id != object_id ||
        strcmp(object.name, "Project Reopen Object") != 0 ||
        !test_float_close(object.transform.position.x, 3.0f))
    {
        goto cleanup;
    }

    object.transform.position.x = 9.0f;
    (void)snprintf(
        object.name,
        sizeof(object.name),
        "%s",
        "Continued Project Edit");
    if (sandbox3d_game_authoring_update_object_for_entity(
            reopened_authoring, reopened_entity, &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_save(reopened_authoring, project_root) !=
        HENKA_SUCCESS)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(reopened_authoring);
    reopened_authoring = NULL;
    henka_scene_destroy(reopened_scene);
    reopened_scene = NULL;

    open_result = sandbox3d_game_authoring_open_project(
        project_root, &continued_scene, &continued_authoring);
    if (open_result != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            continued_authoring, object_id, &continued_entity) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            continued_authoring, continued_entity, &continued_id, &continued_object) !=
            HENKA_SUCCESS ||
        continued_id != object_id ||
        strcmp(continued_object.name, "Continued Project Edit") != 0 ||
        !test_float_close(continued_object.transform.position.x, 9.0f))
    {
        goto cleanup;
    }
    success = 1;

cleanup:
    sandbox3d_game_authoring_destroy(continued_authoring);
    sandbox3d_game_authoring_destroy(reopened_authoring);
    sandbox3d_game_authoring_destroy(source_authoring);
    henka_scene_destroy(continued_scene);
    henka_scene_destroy(reopened_scene);
    henka_scene_destroy(source_scene);
    (void)remove("build/test_tmp/project_reopen_root/henka.project");
    (void)remove("build/test_tmp/project_reopen_root/authoritative.hscene");
    return success;
}

static int test_project_reopen_preserves_hierarchy_edit(void)
{
    const char* project_root =
        "build/test_tmp/project_hierarchy_reopen_root";
    const char* scene_path = "hierarchy.hscene";
    const char* manifest_path =
        "build/test_tmp/project_hierarchy_reopen_root/henka.project";
    const char* scene_file_path =
        "build/test_tmp/project_hierarchy_reopen_root/hierarchy.hscene";
    henka_scene* source_scene = NULL;
    henka_scene* first_scene = NULL;
    henka_scene* second_scene = NULL;
    sandbox3d_game_authoring* source_authoring = NULL;
    sandbox3d_game_authoring* first_authoring = NULL;
    sandbox3d_game_authoring* second_authoring = NULL;
    henka_engine* engine = NULL;
    henka_engine_config config = {0};
    henka_entity source_parent = HENKA_INVALID_ENTITY;
    henka_entity source_child = HENKA_INVALID_ENTITY;
    henka_entity first_parent = HENKA_INVALID_ENTITY;
    henka_entity first_child = HENKA_INVALID_ENTITY;
    henka_entity second_parent = HENKA_INVALID_ENTITY;
    henka_entity second_child = HENKA_INVALID_ENTITY;
    henka_entity actual_parent = HENKA_INVALID_ENTITY;
    henka_scene_document_id parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id first_child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id second_child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object child_object;
    henka_scene_document_object first_child_object;
    henka_scene_document_object second_child_object;
    henka_transform parent_transform = henka_transform_identity();
    henka_transform child_transform = henka_transform_identity();
    henka_camera camera;
    int success = 0;

    (void)remove(manifest_path);
    (void)remove(scene_file_path);
    parent_transform.position = (henka_vec3){10.0f, 2.0f, -3.0f};
    child_transform.position = (henka_vec3){1.0f, 3.0f, 4.0f};
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    if (!test_ensure_directory("build/test_tmp") ||
        !test_ensure_directory(project_root) ||
        henka_scene_create(&source_scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(source_scene, &camera) != HENKA_SUCCESS ||
        (source_parent = henka_scene_create_entity_named(
            source_scene, "Hierarchy Project Parent")) == HENKA_INVALID_ENTITY ||
        (source_child = henka_scene_create_entity_named(
            source_scene, "Hierarchy Project Child")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_transform(
            source_scene, source_parent, parent_transform) != HENKA_SUCCESS ||
        henka_scene_set_entity_transform(
            source_scene, source_child, child_transform) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(
            source_scene,
            source_child,
            source_parent,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            source_scene, scene_path, &source_authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            source_authoring, source_child, &child_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            source_authoring, source_parent, &parent_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            source_authoring, source_child, &child_id, &child_object) !=
            HENKA_SUCCESS ||
        child_object.parent_id != parent_id ||
        sandbox3d_game_authoring_save(source_authoring, project_root) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(source_authoring);
    source_authoring = NULL;
    henka_scene_destroy(source_scene);
    source_scene = NULL;

    config.application_name = "Henka Hierarchy Project Reopen Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_open_project_with_engine(
            project_root,
            engine,
            &first_scene,
            &first_authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            first_authoring, parent_id, &first_parent) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            first_authoring, child_id, &first_child) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            first_scene, first_child, &actual_parent) != HENKA_SUCCESS ||
        actual_parent != first_parent ||
        sandbox3d_game_authoring_get_object_for_entity(
            first_authoring,
            first_child,
            &first_child_id,
            &first_child_object) != HENKA_SUCCESS ||
        first_child_id != child_id ||
        first_child_object.parent_id != parent_id)
    {
        goto cleanup;
    }

    (void)snprintf(
        first_child_object.name,
        sizeof(first_child_object.name),
        "%s",
        "Continued Hierarchy Child");
    first_child_object.transform.position.x = 6.5f;
    if (sandbox3d_game_authoring_update_object_for_entity(
            first_authoring, first_child, &first_child_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_unparent_entity(
            first_authoring,
            first_child,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(first_authoring, project_root) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(first_authoring);
    first_authoring = NULL;
    henka_scene_destroy(first_scene);
    first_scene = NULL;

    if (sandbox3d_game_authoring_open_project_with_engine(
            project_root,
            engine,
            &second_scene,
            &second_authoring) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_entity_for_document_id(
            second_authoring, child_id, &second_child) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_entity_for_document_id(
            second_authoring, parent_id, &second_parent) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_scene_get_entity_parent(
            second_scene, second_child, &actual_parent) != HENKA_SUCCESS ||
        actual_parent != HENKA_INVALID_ENTITY ||
        second_parent == HENKA_INVALID_ENTITY)
    {
        goto cleanup;
    }
    if (sandbox3d_game_authoring_get_object_for_entity(
            second_authoring,
            second_child,
            &second_child_id,
            &second_child_object) != HENKA_SUCCESS ||
        second_child_id != child_id ||
        second_child_object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        strcmp(second_child_object.name, "Continued Hierarchy Child") != 0 ||
        !test_float_close(second_child_object.transform.position.x, -3.5f))
    {
        goto cleanup;
    }

    success = 1;

cleanup:
    sandbox3d_game_authoring_destroy(second_authoring);
    sandbox3d_game_authoring_destroy(first_authoring);
    sandbox3d_game_authoring_destroy(source_authoring);
    henka_scene_destroy(second_scene);
    henka_scene_destroy(first_scene);
    henka_scene_destroy(source_scene);
    henka_engine_destroy(engine);
    (void)remove(manifest_path);
    (void)remove(scene_file_path);
    (void)test_remove_directory(project_root);
    return success;
}

static int test_project_open_reopen_continues_authoring_mesh_edit(void)
{
    const char* project_root =
        "build/test_tmp/project_open_continue_root";
    const char* scene_path = "authored_project.hscene";
    const char* source_path =
        "build/test_tmp/project_open_continue_root/authored_source.hams";
    const char* manifest_path =
        "build/test_tmp/project_open_continue_root/henka.project";
    const char* scene_file_path =
        "build/test_tmp/project_open_continue_root/authored_project.hscene";
    henka_authoring_mesh* source_mesh = NULL;
    henka_scene* source_scene = NULL;
    henka_scene* first_scene = NULL;
    henka_scene* second_scene = NULL;
    sandbox3d_game_authoring* source_authoring = NULL;
    sandbox3d_game_authoring* first_authoring = NULL;
    sandbox3d_game_authoring* second_authoring = NULL;
    henka_engine* engine = NULL;
    henka_engine_config config = {0};
    henka_authoring_mesh_desc description = henka_authoring_mesh_desc_default();
    henka_entity source_entity = HENKA_INVALID_ENTITY;
    henka_entity first_entity = HENKA_INVALID_ENTITY;
    henka_entity second_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id source_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id first_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id second_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_mesh* first_mesh = NULL;
    henka_mesh* second_mesh = NULL;
    henka_camera camera;
    int success = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_ensure_directory(project_root) ||
        henka_authoring_mesh_create_box(
            &description,
            2.0f,
            3.0f,
            4.0f,
            &source_mesh) != HENKA_SUCCESS ||
        source_mesh == NULL ||
        henka_authoring_mesh_save_file(source_mesh, source_path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&source_scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(source_scene, &camera) != HENKA_SUCCESS ||
        (source_entity = henka_scene_create_entity_named(
            source_scene, "Open Project Mesh")) == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            source_scene, scene_path, &source_authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            source_authoring, source_entity, &source_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            source_authoring, source_entity, &source_id, &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(
        object.source.path,
        sizeof(object.source.path),
        "%s",
        "authored_source.hams");
    if (sandbox3d_game_authoring_update_object_for_entity(
            source_authoring, source_entity, &object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(source_authoring, project_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(source_authoring);
    source_authoring = NULL;
    henka_scene_destroy(source_scene);
    source_scene = NULL;
    henka_authoring_mesh_destroy(source_mesh);
    source_mesh = NULL;

    config.application_name = "Henka Project Open Continue Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_open_project_with_engine(
            project_root,
            engine,
            &first_scene,
            &first_authoring) != HENKA_SUCCESS ||
        first_scene == NULL ||
        first_authoring == NULL ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            first_authoring, source_id, &first_entity) != HENKA_SUCCESS ||
        !henka_scene_is_entity_valid(first_scene, first_entity) ||
        henka_scene_get_entity_mesh(first_scene, first_entity, &first_mesh) !=
            HENKA_SUCCESS ||
        first_mesh == NULL ||
        sandbox3d_game_authoring_get_object_for_entity(
            first_authoring, first_entity, &first_id, &object) != HENKA_SUCCESS ||
        first_id != source_id ||
        strcmp(object.name, "Open Project Mesh") != 0)
    {
        goto cleanup;
    }

    object.transform.position.x = 7.25f;
    (void)snprintf(
        object.name,
        sizeof(object.name),
        "%s",
        "Continued Open Project Mesh");
    if (sandbox3d_game_authoring_update_object_for_entity(
            first_authoring, first_entity, &object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(first_authoring, project_root) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    sandbox3d_game_authoring_destroy(first_authoring);
    first_authoring = NULL;
    henka_scene_destroy(first_scene);
    first_scene = NULL;

    if (sandbox3d_game_authoring_open_project_with_engine(
            project_root,
            engine,
            &second_scene,
            &second_authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            second_authoring, source_id, &second_entity) != HENKA_SUCCESS ||
        !henka_scene_is_entity_valid(second_scene, second_entity) ||
        henka_scene_get_entity_mesh(second_scene, second_entity, &second_mesh) !=
            HENKA_SUCCESS ||
        second_mesh == NULL ||
        sandbox3d_game_authoring_get_object_for_entity(
            second_authoring, second_entity, &second_id, &object) != HENKA_SUCCESS ||
        second_id != source_id ||
        strcmp(object.name, "Continued Open Project Mesh") != 0 ||
        !test_float_close(object.transform.position.x, 7.25f))
    {
        goto cleanup;
    }
    success = 1;

cleanup:
    sandbox3d_game_authoring_destroy(second_authoring);
    sandbox3d_game_authoring_destroy(first_authoring);
    sandbox3d_game_authoring_destroy(source_authoring);
    henka_scene_destroy(second_scene);
    henka_scene_destroy(first_scene);
    henka_scene_destroy(source_scene);
    henka_authoring_mesh_destroy(source_mesh);
    henka_engine_destroy(engine);
    (void)remove(source_path);
    (void)remove(manifest_path);
    (void)remove(scene_file_path);
    (void)remove(project_root);
    return success;
}

static int test_scene_delete_transaction_removes_only_selected_file(void)
{
#if defined(_WIN32)
    const char* project_root =
        "build/test_tmp/project_scene_delete_transaction_root";
    const char* scenes_directory =
        "build/test_tmp/project_scene_delete_transaction_root/Scenes";
    const char* scene_relative_path = "Scenes/remove.hscene";
    const char* scene_path =
        "build/test_tmp/project_scene_delete_transaction_root/Scenes/remove.hscene";
    const char* mixed_case_scene_relative_path = "Scenes/remove.HsCeNe";
    const char* mixed_case_scene_path =
        "build/test_tmp/project_scene_delete_transaction_root/Scenes/remove.HsCeNe";
    const char* replacement_backup_path =
        "build/test_tmp/project_scene_delete_transaction_root/Scenes/replaced-original.hscene";
    const char* locked_scene_path =
        "build/test_tmp/project_scene_delete_transaction_root/Scenes/locked.hscene";
    const char* non_scene_path =
        "build/test_tmp/project_scene_delete_transaction_root/Scenes/readme.txt";
    const char* outside_scenes_directory =
        "build/test_tmp/project_scene_delete_transaction_external";
    const char* retained_scene_path =
        "build/test_tmp/project_scene_delete_transaction_root/Scenes/keep.hscene";
    const char* manifest_path =
        "build/test_tmp/project_scene_delete_transaction_root/henka.project";
    const char* manifest_snapshot_path =
        "build/test_tmp/project_scene_delete_transaction_root/manifest.before";
    const char* retained_contents = "retained scene content\n";
    const char* replacement_contents = "replacement must survive\n";
    const char* locked_contents = "locked scene content\n";
    const char* manifest_contents =
        "schema_version=1\nstartup_scene=Scenes/startup.hscene\n";
    sandbox3d_project_file_identity selected_identity;
    sandbox3d_project_file_identity mixed_case_identity;
    sandbox3d_project_file_identity replacement_identity;
    sandbox3d_project_file_identity locked_identity;
    sandbox3d_project_file_identity reparse_identity;
    wchar_t locked_scene_path_wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    HANDLE locked_scene_handle = INVALID_HANDLE_VALUE;
    int success = 0;
    int fixture_owned = 0;
    int reparse_directory_moved = 0;
    int reparse_link_created = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_create_directory(project_root))
    {
        fprintf(stderr, "scene delete fixture root is unavailable or already owned\n");
        goto cleanup;
    }
    fixture_owned = 1;
    if (!test_create_directory(scenes_directory) ||
        !test_write_file(scene_path, "selected scene content\n") ||
        !test_write_file(retained_scene_path, retained_contents) ||
        !test_write_file(manifest_path, manifest_contents) ||
        !test_copy_file(manifest_path, manifest_snapshot_path) ||
        sandbox3d_project_path_get_file_identity(
            scene_path, &selected_identity) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene delete fixture setup failed\n");
        goto cleanup;
    }

    if (sandbox3d_project_delete_scene_transaction(
            project_root, scene_relative_path, &selected_identity) != HENKA_SUCCESS ||
        test_file_exists(scene_path) ||
        !test_file_matches_text(retained_scene_path, retained_contents) ||
        !test_files_equal(manifest_path, manifest_snapshot_path))
    {
        fprintf(stderr,
            "scene delete did not remove only the selected file\n");
        goto cleanup;
    }

    if (!test_write_file(mixed_case_scene_path, "mixed-case scene content\n") ||
        sandbox3d_project_path_get_file_identity(
            mixed_case_scene_path, &mixed_case_identity) != HENKA_SUCCESS ||
        sandbox3d_project_delete_scene_transaction(
            project_root, mixed_case_scene_relative_path,
            &mixed_case_identity) != HENKA_SUCCESS ||
        test_file_exists(mixed_case_scene_path) ||
        !test_file_matches_text(retained_scene_path, retained_contents) ||
        !test_files_equal(manifest_path, manifest_snapshot_path))
    {
        fprintf(stderr,
            "scene delete rejected a case-insensitive scene extension or changed another file\n");
        goto cleanup;
    }

    if (sandbox3d_project_delete_scene_transaction(
            project_root, scene_relative_path, &selected_identity) == HENKA_SUCCESS ||
        sandbox3d_project_delete_scene_transaction(
            project_root, "../outside.hscene", &selected_identity) == HENKA_SUCCESS ||
        sandbox3d_project_delete_scene_transaction(
            project_root, "Scenes", &selected_identity) == HENKA_SUCCESS ||
        !test_write_file(non_scene_path, "not a scene\n") ||
        sandbox3d_project_delete_scene_transaction(
            project_root, "Scenes/readme.txt", &selected_identity) == HENKA_SUCCESS ||
        !test_file_matches_text(retained_scene_path, retained_contents) ||
        !test_files_equal(manifest_path, manifest_snapshot_path))
    {
        fprintf(stderr,
            "scene delete accepted a missing, escaping, or non-file target\n");
        goto cleanup;
    }

    if (!test_write_file(scene_path, "reviewed original\n") ||
        sandbox3d_project_path_get_file_identity(
            scene_path, &replacement_identity) != HENKA_SUCCESS ||
        MoveFileA(scene_path, replacement_backup_path) == 0 ||
        !test_write_file(scene_path, replacement_contents) ||
        sandbox3d_project_delete_scene_transaction(
            project_root, scene_relative_path,
            &replacement_identity) == HENKA_SUCCESS ||
        !test_file_matches_text(scene_path, replacement_contents) ||
        !test_file_matches_text(replacement_backup_path, "reviewed original\n"))
    {
        fprintf(stderr,
            "scene delete did not preserve a replacement file created after confirmation\n");
        goto cleanup;
    }

    if (!test_write_file(locked_scene_path, locked_contents) ||
        sandbox3d_project_path_get_file_identity(
            locked_scene_path, &locked_identity) != HENKA_SUCCESS ||
        !test_path_to_wide(
            locked_scene_path, CP_UTF8, MB_ERR_INVALID_CHARS,
            locked_scene_path_wide,
            sizeof(locked_scene_path_wide) / sizeof(locked_scene_path_wide[0])))
    {
        fprintf(stderr, "locked scene deletion fixture setup failed\n");
        goto cleanup;
    }
    locked_scene_handle = CreateFileW(
        locked_scene_path_wide,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL);
    if (locked_scene_handle == INVALID_HANDLE_VALUE ||
        sandbox3d_project_delete_scene_transaction(
            project_root, "Scenes/locked.hscene", &locked_identity) == HENKA_SUCCESS ||
        !test_file_matches_text(locked_scene_path, locked_contents))
    {
        fprintf(stderr,
            "scene deletion did not fail safely while the target denied delete sharing\n");
        goto cleanup;
    }
    (void)CloseHandle(locked_scene_handle);
    locked_scene_handle = INVALID_HANDLE_VALUE;
    if (sandbox3d_project_delete_scene_transaction(
            project_root, "Scenes/locked.hscene", &locked_identity) != HENKA_SUCCESS ||
        test_file_exists(locked_scene_path))
    {
        fprintf(stderr,
            "scene deletion did not recover after the file lock was released\n");
        goto cleanup;
    }

    if (sandbox3d_project_path_get_file_identity(
            scene_path, &reparse_identity) != HENKA_SUCCESS ||
        MoveFileA(scenes_directory, outside_scenes_directory) == 0)
    {
        fprintf(stderr,
            "ancestor-reparse fixture could not move the original scene directory\n");
        goto cleanup;
    }
    reparse_directory_moved = 1;
    {
        const int link_result = test_create_directory_link(
            scenes_directory, "..\\project_scene_delete_transaction_external");
        if (link_result < 0)
        {
            fprintf(stderr, "ancestor-reparse fixture creation failed unexpectedly\n");
            goto cleanup;
        }
        if (link_result == 0)
        {
            if (MoveFileA(outside_scenes_directory, scenes_directory) == 0)
            {
                fprintf(stderr,
                    "ancestor-reparse fixture could not restore its directory\n");
                goto cleanup;
            }
            reparse_directory_moved = 0;
            puts("Scene deletion ancestor-reparse replacement was not exercised (host policy denied link creation).");
        }
        else
        {
            reparse_link_created = 1;
            if (sandbox3d_project_delete_scene_transaction(
                    project_root, scene_relative_path,
                    &reparse_identity) == HENKA_SUCCESS ||
                !test_file_matches_text(scene_path, replacement_contents))
            {
                fprintf(stderr,
                    "scene deletion followed a replaced ancestor reparse point to the same file identity\n");
                goto cleanup;
            }
        }
    }
    success = 1;

cleanup:
    if (locked_scene_handle != INVALID_HANDLE_VALUE)
    {
        (void)CloseHandle(locked_scene_handle);
    }
    if (fixture_owned)
    {
        if (reparse_link_created)
        {
            (void)RemoveDirectoryA(scenes_directory);
        }
        if (reparse_directory_moved)
        {
            (void)MoveFileA(outside_scenes_directory, scenes_directory);
        }
        (void)remove(scene_path);
        (void)remove(mixed_case_scene_path);
        (void)remove(replacement_backup_path);
        (void)remove(locked_scene_path);
        (void)remove(non_scene_path);
        (void)remove(retained_scene_path);
        (void)remove(manifest_path);
        (void)remove(manifest_snapshot_path);
        (void)test_remove_directory(scenes_directory);
        (void)test_remove_directory(project_root);
    }
    return success;
#else
    return 1;
#endif
}

static int test_scene_delete_transaction_targets_utf8_filename(void)
{
#if defined(_WIN32)
    const char* project_root =
        "build/test_tmp/project_scene_delete_utf8_root";
    const char* scenes_directory =
        "build/test_tmp/project_scene_delete_utf8_root/Scenes";
    const char* scene_relative_path = "Scenes/\xC3\xA9.hscene";
    const char* scene_path =
        "build/test_tmp/project_scene_delete_utf8_root/Scenes/\xC3\xA9.hscene";
    const char* scene_contents = "UTF-8 scene target\n";
    const char* decoy_contents = "ANSI-decoded decoy\n";
    wchar_t utf8_scene_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    wchar_t ansi_scene_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    sandbox3d_project_file_identity scene_identity;
    int success = 0;
    int fixture_owned = 0;
    int decoy_created = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_create_directory(project_root))
    {
        fprintf(stderr, "UTF-8 scene deletion fixture root is unavailable or already owned\n");
        goto cleanup;
    }
    fixture_owned = 1;
    if (!test_create_directory(scenes_directory) ||
        !test_path_to_wide(
            scene_path, CP_UTF8, MB_ERR_INVALID_CHARS,
            utf8_scene_path, sizeof(utf8_scene_path) / sizeof(utf8_scene_path[0])) ||
        !test_write_file_wide(utf8_scene_path, scene_contents) ||
        sandbox3d_project_path_get_file_identity(
            scene_path, &scene_identity) != HENKA_SUCCESS)
    {
        fprintf(stderr, "UTF-8 scene deletion fixture setup failed\n");
        goto cleanup;
    }

    if (test_path_to_wide(
            scene_path, CP_ACP, 0, ansi_scene_path,
            sizeof(ansi_scene_path) / sizeof(ansi_scene_path[0])) &&
        wcscmp(utf8_scene_path, ansi_scene_path) != 0)
    {
        if (!test_write_file_wide(ansi_scene_path, decoy_contents))
        {
            fprintf(stderr, "ANSI-decoded UTF-8 decoy setup failed\n");
            goto cleanup;
        }
        decoy_created = 1;
    }

    if (sandbox3d_project_delete_scene_transaction(
            project_root, scene_relative_path, &scene_identity) != HENKA_SUCCESS ||
        test_file_exists_wide(utf8_scene_path) ||
        (decoy_created &&
            (!test_file_exists_wide(ansi_scene_path) ||
             !test_file_matches_text_wide(ansi_scene_path, decoy_contents))))
    {
        fprintf(stderr,
            "UTF-8 scene deletion did not remove the intended Unicode file and preserve an ANSI-decoded decoy\n");
        goto cleanup;
    }
    success = 1;

cleanup:
    if (fixture_owned)
    {
        if (test_path_to_wide(
                scene_path, CP_UTF8, MB_ERR_INVALID_CHARS,
                utf8_scene_path,
                sizeof(utf8_scene_path) / sizeof(utf8_scene_path[0])))
        {
            (void)DeleteFileW(utf8_scene_path);
        }
        if (decoy_created)
        {
            (void)DeleteFileW(ansi_scene_path);
        }
        (void)test_remove_directory(scenes_directory);
        (void)test_remove_directory(project_root);
    }
    return success;
#else
    return 1;
#endif
}

static int test_game_authoring_delete_preserves_active_and_startup_state(void)
{
#if defined(_WIN32)
    const char* project_root =
        "build/test_tmp/project_scene_delete_authoring_root";
    const char* scenes_directory =
        "build/test_tmp/project_scene_delete_authoring_root/Scenes";
    const char* active_relative_path = "Scenes/active.hscene";
    const char* deletable_relative_path = "Scenes/other.hscene";
    const char* active_path =
        "build/test_tmp/project_scene_delete_authoring_root/Scenes/active.hscene";
    const char* deletable_path =
        "build/test_tmp/project_scene_delete_authoring_root/Scenes/other.hscene";
    const char* manifest_path =
        "build/test_tmp/project_scene_delete_authoring_root/henka.project";
    const char* manifest_snapshot_path =
        "build/test_tmp/project_scene_delete_authoring_root/manifest.before";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    sandbox3d_project_file_identity active_identity;
    sandbox3d_project_file_identity deletable_identity;
    henka_camera camera;
    henka_transform changed_transform = henka_transform_identity();
    henka_transform observed_transform = henka_transform_identity();
    bool has_unsaved_changes = false;
    char startup_scene[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES] = {0};
    int success = 0;
    int fixture_owned = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_create_directory(project_root))
    {
        fprintf(stderr,
            "scene delete authoring fixture root is unavailable or already owned\n");
        goto cleanup;
    }
    fixture_owned = 1;
    if (!test_create_directory(scenes_directory))
    {
        goto cleanup;
    }

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 1.0f, 0.1f, 100.0f);
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(scene, "Delete Test Object")) ==
            HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_create(
            scene, active_relative_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_duplicate_scene(
            authoring,
            project_root,
            active_relative_path,
            deletable_relative_path) != HENKA_SUCCESS ||
        !test_file_exists(active_path) || !test_file_exists(deletable_path) ||
        !test_copy_file(manifest_path, manifest_snapshot_path))
    {
        fprintf(stderr, "scene delete authoring fixture setup failed\n");
        goto cleanup;
    }

    if (sandbox3d_project_path_get_file_identity(
            active_path, &active_identity) != HENKA_SUCCESS ||
        sandbox3d_project_path_get_file_identity(
            deletable_path, &deletable_identity) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene delete authoring identity capture failed\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_delete_scene(
            authoring, project_root, active_relative_path,
            &active_identity) == HENKA_SUCCESS ||
        !test_file_exists(active_path) || !test_file_exists(deletable_path))
    {
        fprintf(stderr, "scene deletion removed the active document\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_set_startup_scene(
            authoring, project_root, deletable_relative_path) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_delete_scene(
            authoring, project_root, deletable_relative_path,
            &deletable_identity) == HENKA_SUCCESS ||
        !test_file_exists(deletable_path) ||
        sandbox3d_game_authoring_set_startup_scene(
            authoring, project_root, active_relative_path) != HENKA_SUCCESS)
    {
        fprintf(stderr,
            "scene deletion did not protect the pending startup scene\n");
        goto cleanup;
    }

    if (!test_write_file(
            manifest_path,
            "schema_version=1\nstartup_scene=Scenes/other.hscene\n") ||
        sandbox3d_game_authoring_delete_scene(
            authoring, project_root, deletable_relative_path,
            &deletable_identity) == HENKA_SUCCESS ||
        !test_file_exists(deletable_path) ||
        !test_copy_file(manifest_snapshot_path, manifest_path))
    {
        fprintf(stderr,
            "scene deletion did not reject a stale persisted startup manifest\n");
        goto cleanup;
    }

    changed_transform.position.x = 4.25f;
    if (henka_scene_set_entity_transform(
            scene, entity, changed_transform) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        sandbox3d_game_authoring_delete_scene(
            authoring, project_root, deletable_relative_path,
            &deletable_identity) != HENKA_SUCCESS ||
        test_file_exists(deletable_path) || !test_file_exists(active_path) ||
        !test_files_equal(manifest_path, manifest_snapshot_path) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            active_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, active_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        henka_scene_get_entity_transform(
            scene, entity, &observed_transform) != HENKA_SUCCESS ||
        !test_float_close(
            observed_transform.position.x, changed_transform.position.x))
    {
        fprintf(stderr,
            "deleting an inactive scene changed active, startup, manifest, or dirty state\n");
        goto cleanup;
    }

    success = 1;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    if (fixture_owned)
    {
        (void)remove(deletable_path);
        (void)remove(active_path);
        (void)remove(manifest_path);
        (void)remove(manifest_snapshot_path);
        (void)test_remove_directory(scenes_directory);
        (void)test_remove_directory(project_root);
    }
    return success;
#else
    return 1;
#endif
}

static int test_scene_duplicate_transaction_is_atomic(void)
{
#if defined(_WIN32)
    const char* project_root =
        "build/test_tmp/project_scene_duplicate_transaction_root";
    const char* scenes_directory =
        "build/test_tmp/project_scene_duplicate_transaction_root/Scenes";
    const char* source_relative_path = "Scenes/source.hscene";
    const char* destination_relative_path = "Scenes/copy.hscene";
    const char* missing_relative_path = "Scenes/missing.hscene";
    const char* source_path =
        "build/test_tmp/project_scene_duplicate_transaction_root/Scenes/source.hscene";
    const char* destination_path =
        "build/test_tmp/project_scene_duplicate_transaction_root/Scenes/copy.hscene";
    const char* manifest_path =
        "build/test_tmp/project_scene_duplicate_transaction_root/henka.project";
    const char* source_snapshot_path =
        "build/test_tmp/project_scene_duplicate_transaction_root/source.before";
    const char* manifest_snapshot_path =
        "build/test_tmp/project_scene_duplicate_transaction_root/manifest.before";
    int success = 0;
    int fixture_owned = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_create_directory(project_root))
    {
        fprintf(stderr, "scene duplicate fixture root is unavailable or already owned\n");
        goto cleanup;
    }
    fixture_owned = 1;
    if (!test_create_directory(scenes_directory) ||
        !test_write_file(source_path, "valid-bytes-owned-by-duplicate-test\n") ||
        !test_write_file(manifest_path, "schema_version=1\nstartup_scene=Scenes/source.hscene\n") ||
        !test_copy_file(source_path, source_snapshot_path) ||
        !test_copy_file(manifest_path, manifest_snapshot_path))
    {
        fprintf(stderr, "scene duplicate fixture setup failed\n");
        goto cleanup;
    }

    if (sandbox3d_project_duplicate_scene_transaction(
            project_root, source_relative_path, destination_relative_path) !=
            HENKA_SUCCESS ||
        !test_files_equal(source_snapshot_path, source_path) ||
        !test_files_equal(source_snapshot_path, destination_path) ||
        !test_files_equal(manifest_snapshot_path, manifest_path) ||
        !test_scene_move_temporary_files_are_cleaned(
            project_root, scenes_directory))
    {
        fprintf(stderr, "scene duplicate did not publish an exact independent copy\n");
        goto cleanup;
    }

    if (!test_write_file(destination_path, "preexisting destination must survive\n") ||
        sandbox3d_project_duplicate_scene_transaction(
            project_root, source_relative_path, destination_relative_path) ==
            HENKA_SUCCESS ||
        !test_file_matches_text(
            destination_path, "preexisting destination must survive\n") ||
        sandbox3d_project_duplicate_scene_transaction(
            project_root, source_relative_path, source_relative_path) ==
            HENKA_SUCCESS ||
        sandbox3d_project_duplicate_scene_transaction(
            project_root, missing_relative_path, "Scenes/missing-copy.hscene") ==
            HENKA_SUCCESS ||
        !test_files_equal(source_snapshot_path, source_path) ||
        !test_files_equal(manifest_snapshot_path, manifest_path) ||
        !test_scene_move_temporary_files_are_cleaned(
            project_root, scenes_directory))
    {
        fprintf(stderr, "scene duplicate rejection changed protected files or leaked staging data\n");
        goto cleanup;
    }

    success = 1;

cleanup:
    if (fixture_owned)
    {
        (void)remove(source_path);
        (void)remove(destination_path);
        (void)remove(manifest_path);
        (void)remove(source_snapshot_path);
        (void)remove(manifest_snapshot_path);
        (void)test_remove_directory(scenes_directory);
        (void)test_remove_directory(project_root);
    }
    return success;
#else
    return 1;
#endif
}

static int test_game_authoring_duplicate_preserves_live_state(void)
{
#if defined(_WIN32)
    const char* project_root =
        "build/test_tmp/project_scene_duplicate_authoring_root";
    const char* scenes_directory =
        "build/test_tmp/project_scene_duplicate_authoring_root/Scenes";
    const char* source_relative_path = "Scenes/source.hscene";
    const char* destination_relative_path = "Scenes/copy.hscene";
    const char* source_path =
        "build/test_tmp/project_scene_duplicate_authoring_root/Scenes/source.hscene";
    const char* destination_path =
        "build/test_tmp/project_scene_duplicate_authoring_root/Scenes/copy.hscene";
    const char* manifest_path =
        "build/test_tmp/project_scene_duplicate_authoring_root/henka.project";
    const char* source_snapshot_path =
        "build/test_tmp/project_scene_duplicate_authoring_root/source.before";
    const char* manifest_snapshot_path =
        "build/test_tmp/project_scene_duplicate_authoring_root/manifest.before";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_entity observed_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_camera camera;
    henka_transform saved_transform = henka_transform_identity();
    henka_transform dirty_transform = henka_transform_identity();
    henka_transform observed_transform = henka_transform_identity();
    char startup_scene[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES] = {0};
    bool has_unsaved_changes = false;
    int success = 0;
    int fixture_owned = 0;

    if (!test_ensure_directory("build/test_tmp") ||
        !test_create_directory(project_root))
    {
        fprintf(stderr, "scene duplicate authoring fixture root is unavailable or already owned\n");
        goto cleanup;
    }
    fixture_owned = 1;
    if (!test_create_directory(scenes_directory))
    {
        goto cleanup;
    }

    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 1.0f, 0.1f, 100.0f);
    saved_transform.position.x = 2.0f;
    dirty_transform.position.x = 5.0f;
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(
            scene, "Duplicate Source Object")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_transform(
            scene, entity, saved_transform) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            scene, source_relative_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS ||
        !test_copy_file(source_path, source_snapshot_path) ||
        !test_copy_file(manifest_path, manifest_snapshot_path) ||
        henka_scene_set_entity_transform(
            scene, entity, dirty_transform) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, source_relative_path) != 0)
    {
        fprintf(stderr, "scene duplicate authoring fixture setup failed\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_duplicate_scene(
            authoring,
            project_root,
            source_relative_path,
            destination_relative_path) != HENKA_SUCCESS ||
        !test_files_equal(source_snapshot_path, source_path) ||
        !test_files_equal(source_snapshot_path, destination_path) ||
        !test_files_equal(manifest_snapshot_path, manifest_path) ||
        strcmp(sandbox3d_game_authoring_get_relative_path(authoring),
            source_relative_path) != 0 ||
        sandbox3d_game_authoring_get_startup_scene(
            authoring, startup_scene, sizeof(startup_scene)) != HENKA_SUCCESS ||
        strcmp(startup_scene, source_relative_path) != 0 ||
        sandbox3d_game_authoring_has_unsaved_changes(
            authoring, &has_unsaved_changes) != HENKA_SUCCESS ||
        !has_unsaved_changes ||
        henka_scene_get_entity_transform(
            scene, entity, &observed_transform) != HENKA_SUCCESS ||
        !test_transform_close(&observed_transform, &dirty_transform) ||
        sandbox3d_game_authoring_get_entity_for_document_id(
            authoring, document_id, &observed_entity) != HENKA_SUCCESS ||
        observed_entity != entity ||
        sandbox3d_game_authoring_validate_scene_document_path(
            project_root, destination_relative_path) != HENKA_SUCCESS ||
        !test_scene_move_temporary_files_are_cleaned(
            project_root, scenes_directory))
    {
        fprintf(stderr, "scene duplicate changed the active draft or failed to create a loadable copy\n");
        goto cleanup;
    }

    success = 1;

cleanup:
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    if (fixture_owned)
    {
        (void)remove(source_path);
        (void)remove(destination_path);
        (void)remove(manifest_path);
        (void)remove(source_snapshot_path);
        (void)remove(manifest_snapshot_path);
        (void)test_remove_directory(scenes_directory);
        (void)test_remove_directory(project_root);
    }
    return success;
#else
    return 1;
#endif
}

static int test_authored_precipitation_project_transaction(void)
{
    const char* root="build/test_tmp/precipitation_project_fixture";
    const char* scene_path="build/test_tmp/precipitation_project_fixture/storm.hscene";
    const char* manifest_path="build/test_tmp/precipitation_project_fixture/henka.project";
    const henka_scene_precipitation_desc weather={.rain=.8f,.snow=.2f,.wind={1,-2},.rain_offset={10,20,30},
        .snow_offset={40,50,60},.storm_strength=.5f,.storm_phase=3.5f};
    henka_scene *scene=NULL,*reopened=NULL;sandbox3d_game_authoring *authoring=NULL,*other=NULL;
    henka_scene_precipitation_desc seen={0};bool dirty=false;int ok=0,owned=0;
    const size_t baseline=henka_memory_get_allocation_count();
#define PRECIP_CHECK(e) do{if(!(e)){fprintf(stderr,"precipitation project line %d: %s\n",__LINE__,#e);goto cleanup;}}while(0)
    PRECIP_CHECK(test_ensure_directory("build/test_tmp")&&test_create_directory(root));owned=1;
    PRECIP_CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    PRECIP_CHECK(sandbox3d_game_authoring_create(scene,"storm.hscene",&authoring)==HENKA_SUCCESS);
    PRECIP_CHECK(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    PRECIP_CHECK(henka_scene_set_precipitation(scene,weather)==HENKA_SUCCESS);
    PRECIP_CHECK(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty)==HENKA_SUCCESS&&dirty);
    PRECIP_CHECK(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    PRECIP_CHECK(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty)==HENKA_SUCCESS&&!dirty);
    PRECIP_CHECK(sandbox3d_game_authoring_open_project(root,&reopened,&other)==HENKA_SUCCESS);
    PRECIP_CHECK(henka_scene_get_precipitation(reopened,&seen)==HENKA_SUCCESS&&seen.rain==weather.rain&&seen.snow==weather.snow&&
        seen.wind.x==weather.wind.x&&seen.wind.y==weather.wind.y&&seen.rain_offset.z==weather.rain_offset.z&&
        seen.snow_offset.z==weather.snow_offset.z&&seen.storm_strength==weather.storm_strength&&seen.storm_phase==weather.storm_phase);
    PRECIP_CHECK(sandbox3d_game_authoring_start_play(other)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(other);
    PRECIP_CHECK(play&&play!=reopened&&henka_scene_get_precipitation(play,&seen)==HENKA_SUCCESS&&seen.rain==weather.rain);
    PRECIP_CHECK(sandbox3d_game_authoring_pause_play(other)==HENKA_SUCCESS);
    PRECIP_CHECK(sandbox3d_game_authoring_advance_play(other,1.0)==HENKA_ERROR_INVALID_ARGUMENT);
    PRECIP_CHECK(henka_scene_get_precipitation(play,&seen)==HENKA_SUCCESS&&seen.storm_phase==weather.storm_phase);
    PRECIP_CHECK(sandbox3d_game_authoring_step_play(other)==HENKA_SUCCESS);
    PRECIP_CHECK(henka_scene_get_precipitation(play,&seen)==HENKA_SUCCESS&&seen.storm_phase>weather.storm_phase);
    const float stepped_phase=seen.storm_phase;
    PRECIP_CHECK(sandbox3d_game_authoring_resume_play(other)==HENKA_SUCCESS);
    PRECIP_CHECK(sandbox3d_game_authoring_advance_play(other,1.0/60.0)==HENKA_SUCCESS);
    PRECIP_CHECK(henka_scene_get_precipitation(play,&seen)==HENKA_SUCCESS&&seen.storm_phase>stepped_phase);
    PRECIP_CHECK(sandbox3d_game_authoring_stop_play(other)==HENKA_SUCCESS);
    PRECIP_CHECK(henka_scene_get_precipitation(reopened,&seen)==HENKA_SUCCESS&&seen.storm_phase==weather.storm_phase);
    PRECIP_CHECK(sandbox3d_game_authoring_has_unsaved_changes(other,&dirty)==HENKA_SUCCESS&&!dirty);
    ok=1;
cleanup:
    sandbox3d_game_authoring_destroy(other);henka_scene_destroy(reopened);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);
    if(owned){(void)remove(scene_path);(void)remove(manifest_path);(void)test_remove_directory(root);}
    return ok&&henka_memory_get_allocation_count()==baseline;
#undef PRECIP_CHECK
}

static int test_dialogue_binding_project_transaction(void)
{
    const char* root="build/test_tmp/dialogue_binding_root";
    const char* manifest_path="build/test_tmp/dialogue_binding_root/henka.project";
    const char* scene_path="build/test_tmp/dialogue_binding_root/main.hscene";
    const char* second_path="build/test_tmp/dialogue_binding_root/second.hscene";
    const char* asset_a="build/test_tmp/dialogue_binding_root/a.hdlg";
    const char* asset_b="build/test_tmp/dialogue_binding_root/b.hdlg";
    const henka_dialogue_choice choices[]={{1U,"Close",0U}};
    const henka_dialogue_node nodes[]={{1U,"Clerk","Welcome",choices,1U}};
    const henka_dialogue_graph graph={1U,1U,nodes,1U};
    const size_t allocation_baseline=henka_memory_get_allocation_count();
    henka_scene* scene=NULL;
    henka_scene* reopened=NULL;
    sandbox3d_game_authoring* authoring=NULL;
    sandbox3d_game_authoring* reloaded=NULL;
    henka_settings* manifest=NULL;
    henka_scene_document_id id=HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_entity entity=HENKA_INVALID_ENTITY;
    henka_camera camera=henka_camera_create_perspective(60.0f*HENKA_DEG_TO_RAD,1.0f,0.1f,100.0f);
    const char* binding=NULL;
    char key[32];
    int ok=0, owned=0;
    sandbox3d_game_dialogue_binding* preview=NULL;
    size_t preview_count=0U;
#define BIND_CHECK(expr) do { if(!(expr)) { fprintf(stderr,"Dialogue binding contract line %d: %s\n",__LINE__,#expr); goto cleanup; } } while(0)
    BIND_CHECK(test_ensure_directory("build/test_tmp") && test_create_directory(root));
    owned=1;
    BIND_CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    BIND_CHECK(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    entity=henka_scene_create_entity_named(scene,"Clerk");
    BIND_CHECK(entity!=HENKA_INVALID_ENTITY);
    BIND_CHECK(sandbox3d_game_authoring_create(scene,"main.hscene",&authoring)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_register_entity(authoring,entity,&id)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    (void)snprintf(key,sizeof(key),"dialogue.%llu",(unsigned long long)id);
    BIND_CHECK(henka_dialogue_asset_save_file(&graph,root,"a.hdlg")==HENKA_SUCCESS);
    BIND_CHECK(henka_dialogue_asset_save_file(&graph,root,"b.hdlg")==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_get_dialogue_binding(authoring,id,&binding)==HENKA_SUCCESS && !binding);
    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,"a.hdlg")!=HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_get_object_for_entity(authoring,entity,&id,&object)==HENKA_SUCCESS);
    object.interaction.enabled=true;object.interaction.max_distance=3.0f;
    memcpy(object.interaction.prompt,"Talk",sizeof("Talk"));
    BIND_CHECK(sandbox3d_game_authoring_update_object_for_entity(authoring,entity,&object)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    const henka_result failed_bind=sandbox3d_game_authoring_set_dialogue_binding(authoring,id,"a.hdlg");
    henka_memory_test_disable_failures();
    BIND_CHECK(failed_bind!=HENKA_SUCCESS && !sandbox3d_game_authoring_has_unsaved_project_settings(authoring));
    BIND_CHECK(sandbox3d_game_authoring_get_dialogue_binding(authoring,id,&binding)==HENKA_SUCCESS && !binding);
    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,"a.hdlg")==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_has_unsaved_project_settings(authoring));
    BIND_CHECK(sandbox3d_game_authoring_get_dialogue_binding(authoring,id,&binding)==HENKA_SUCCESS && binding && !strcmp(binding,"a.hdlg"));
    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,"../a.hdlg")!=HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,"missing.hdlg")!=HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_undo(authoring)!=HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_unregister_entity(authoring,entity)!=HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_save_as(authoring,root,"second.hscene")!=HENKA_SUCCESS && !test_file_exists(second_path));
    BIND_CHECK(henka_settings_create(&manifest)==HENKA_SUCCESS && henka_settings_load_file_unique(manifest,manifest_path)==HENKA_SUCCESS);
    BIND_CHECK(!henka_settings_has_key(manifest,key));
    /* Preview loads the staged namespace without implicitly saving it. */
    BIND_CHECK(sandbox3d_game_authoring_load_dialogue_bindings_preview(authoring,&preview,&preview_count)==HENKA_SUCCESS);
    BIND_CHECK(preview_count==1U && preview && preview[0].document_id==id && preview[0].dialogue);
    sandbox3d_game_authoring_destroy_dialogue_bindings(preview,preview_count);preview=NULL;preview_count=0U;

    BIND_CHECK(henka_settings_set_string(manifest,"unrelated","keep")==HENKA_SUCCESS && henka_settings_save_file(manifest,manifest_path)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_discard_project_settings(authoring)==HENKA_SUCCESS && !sandbox3d_game_authoring_has_unsaved_project_settings(authoring));
    BIND_CHECK(sandbox3d_game_authoring_load_dialogue_bindings_preview(authoring,&preview,&preview_count)==HENKA_SUCCESS &&
        preview==NULL && preview_count==0U);

    BIND_CHECK(sandbox3d_game_authoring_get_dialogue_binding(authoring,id,&binding)==HENKA_SUCCESS && !binding);
    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,"a.hdlg")==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS && !sandbox3d_game_authoring_has_unsaved_project_settings(authoring));
    BIND_CHECK(henka_settings_load_file_unique(manifest,manifest_path)==HENKA_SUCCESS);
    BIND_CHECK(!strcmp(henka_settings_get_string(manifest,key,""),"a.hdlg") && !strcmp(henka_settings_get_string(manifest,"unrelated",""),"keep"));
    BIND_CHECK(sandbox3d_game_authoring_open_project(root,&reopened,&reloaded)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_get_dialogue_binding(reloaded,id,&binding)==HENKA_SUCCESS && binding && !strcmp(binding,"a.hdlg"));
    sandbox3d_game_authoring_destroy(reloaded);reloaded=NULL;henka_scene_destroy(reopened);reopened=NULL;
    /* The same stable document identity in another authored scene must
     * not silently acquire the startup scene's conversation. */
    BIND_CHECK(test_copy_file(scene_path,second_path));
    BIND_CHECK(sandbox3d_game_authoring_open_scene(root,"second.hscene",&reopened,&reloaded)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_load_dialogue_bindings_preview(reloaded,&preview,&preview_count)==HENKA_SUCCESS &&
        preview==NULL && preview_count==0U);
    BIND_CHECK(sandbox3d_game_authoring_load_dialogue_bindings(reloaded,&preview,&preview_count)!=HENKA_SUCCESS &&
        preview==NULL && preview_count==0U);
    sandbox3d_game_authoring_destroy(reloaded);reloaded=NULL;henka_scene_destroy(reopened);reopened=NULL;
    BIND_CHECK(remove(second_path)==0);

    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,"b.hdlg")==HENKA_SUCCESS);
    /* External namespace mutation is rejected, even if a local draft exists. */
    BIND_CHECK(henka_settings_remove(manifest,key)==HENKA_SUCCESS && henka_settings_save_file(manifest,manifest_path)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_save(authoring,root)!=HENKA_SUCCESS && sandbox3d_game_authoring_has_unsaved_project_settings(authoring));
    BIND_CHECK(henka_settings_load_file_unique(manifest,manifest_path)==HENKA_SUCCESS && !henka_settings_has_key(manifest,key));
    BIND_CHECK(henka_settings_set_string(manifest,key,"a.hdlg")==HENKA_SUCCESS && henka_settings_save_file(manifest,manifest_path)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    BIND_CHECK(henka_settings_load_file_unique(manifest,manifest_path)==HENKA_SUCCESS && !strcmp(henka_settings_get_string(manifest,key,""),"b.hdlg"));
    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,NULL)==HENKA_SUCCESS);
    object.interaction.enabled=false;
    BIND_CHECK(sandbox3d_game_authoring_update_object_for_entity(authoring,entity,&object)!=HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_unregister_entity(authoring,entity)!=HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_undo(authoring)!=HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_discard_project_settings(authoring)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_get_dialogue_binding(authoring,id,&binding)==HENKA_SUCCESS && binding && !strcmp(binding,"b.hdlg"));
    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,NULL)==HENKA_SUCCESS && sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_undo(authoring)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_redo(authoring)==HENKA_SUCCESS);
    /* New unsaved binding blocks a pre-existing redo that would disable the target. */
    BIND_CHECK(sandbox3d_game_authoring_update_object_for_entity(authoring,entity,&object)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_undo(authoring)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,"a.hdlg")==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_redo(authoring)!=HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_set_dialogue_binding(authoring,id,NULL)==HENKA_SUCCESS && !sandbox3d_game_authoring_has_unsaved_project_settings(authoring));
    BIND_CHECK(sandbox3d_game_authoring_redo(authoring)==HENKA_SUCCESS);
    BIND_CHECK(sandbox3d_game_authoring_unregister_entity(authoring,entity)==HENKA_SUCCESS);
    BIND_CHECK(henka_settings_load_file_unique(manifest,manifest_path)==HENKA_SUCCESS && !henka_settings_has_key(manifest,key));
    ok=1;
cleanup:
    sandbox3d_game_authoring_destroy_dialogue_bindings(preview,preview_count);
    henka_settings_destroy(manifest);
    sandbox3d_game_authoring_destroy(reloaded);henka_scene_destroy(reopened);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);
    if(owned){(void)remove(asset_a);(void)remove(asset_b);(void)remove(manifest_path);(void)remove(scene_path);(void)remove(second_path);(void)test_remove_directory(root);}
    if(henka_memory_get_allocation_count()!=allocation_baseline) ok=0;
    if(ok) puts("Dialogue binding staged save/discard/rebind/remove/undo/redo, external namespace and reopen PASS");
#undef BIND_CHECK
    return ok;
}

int main(void)
{
    const char* project_root = "build/test_tmp/project_manifest_root";
    const char* scene_path = "main.hscene";
    const char* wrong_scene_path = "wrong.hscene";
    const char* manifest_path =
        "build/test_tmp/project_manifest_root/henka.project";
    const char* saved_scene_path =
        "build/test_tmp/project_manifest_root/main.hscene";
    henka_scene* scene = NULL;
    henka_camera camera;
    sandbox3d_game_authoring* authoring = NULL;
    sandbox3d_game_authoring* reloader = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id reloader_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_transform authored_transform = henka_transform_identity();
    henka_transform loaded_transform = henka_transform_identity();
    henka_transform changed_transform = henka_transform_identity();
    FILE* manifest = NULL;
    henka_result load_result = HENKA_ERROR_UNKNOWN;
    henka_result transform_result = HENKA_ERROR_UNKNOWN;
    henka_result changed_result = HENKA_ERROR_UNKNOWN;
    henka_result reloader_create_result = HENKA_ERROR_UNKNOWN;
    henka_result reloader_register_result = HENKA_ERROR_UNKNOWN;
    int result = 1;

    if(!test_authored_precipitation_project_transaction()) return 1;
    if(!test_dialogue_binding_project_transaction()) return 1;
    authored_transform.position.x = 4.0f;
    changed_transform.position.x = 11.0f;
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        1.0f,
        0.1f,
        100.0f);
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(scene, "Manifest Object")) ==
            HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_transform(scene, entity, authored_transform) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(
            scene, scene_path, &authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_register_entity(
            authoring, entity, &document_id) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_save(authoring, project_root) != HENKA_SUCCESS)
    {
        fprintf(stderr, "project manifest test failed during save setup\n");
        goto cleanup;
    }

    if (test_open_file(&manifest, manifest_path, "rb") != 0)
    {
        manifest = NULL;
    }
    if (manifest == NULL)
    {
        fprintf(stderr, "project manifest was not written\n");
        goto cleanup;
    }
    fclose(manifest);
    manifest = NULL;

    if ((changed_result = henka_scene_set_entity_transform(
            scene, entity, changed_transform)) != HENKA_SUCCESS ||
        (reloader_create_result = sandbox3d_game_authoring_create(
            scene, wrong_scene_path, &reloader)) != HENKA_SUCCESS ||
        (reloader_register_result = sandbox3d_game_authoring_register_entity(
            reloader, entity, &reloader_document_id)) != HENKA_SUCCESS ||
        reloader_document_id != document_id ||
        (load_result = sandbox3d_game_authoring_load(reloader, project_root)) !=
            HENKA_SUCCESS ||
        (transform_result = henka_scene_get_entity_transform(
            scene, entity, &loaded_transform)) != HENKA_SUCCESS ||
        !test_float_close(loaded_transform.position.x, authored_transform.position.x))
    {
        fprintf(
            stderr,
            "project manifest was not used to select the scene (changed=%d create=%d register=%d load=%d transform=%d x=%f)\n",
            (int)changed_result,
            (int)reloader_create_result,
            (int)reloader_register_result,
            (int)load_result,
            (int)transform_result,
            (double)loaded_transform.position.x);
        goto cleanup;
    }

    if (remove(manifest_path) != 0 ||
        henka_scene_set_entity_transform(scene, entity, changed_transform) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(reloader, project_root) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, entity, &loaded_transform) !=
            HENKA_SUCCESS ||
        !test_float_close(loaded_transform.position.x, authored_transform.position.x))
    {
        fprintf(stderr, "missing project manifest did not use legacy scene path\n");
        goto cleanup;
    }

    if (!test_write_file(
            manifest_path,
            "schema_version=1\nstartup_scene=missing.hscene\n") ||
        henka_scene_set_entity_transform(scene, entity, changed_transform) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(reloader, project_root) == HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, entity, &loaded_transform) !=
            HENKA_SUCCESS ||
        !test_float_close(loaded_transform.position.x, changed_transform.position.x))
    {
        fprintf(stderr, "missing selected scene changed live state\n");
        goto cleanup;
    }

    if (!test_write_file(
            manifest_path,
            "schema_version=1\nstartup_scene=../outside.hscene\n") ||
        henka_scene_set_entity_transform(scene, entity, authored_transform) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(reloader, project_root) == HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, entity, &loaded_transform) !=
            HENKA_SUCCESS ||
        !test_float_close(loaded_transform.position.x, authored_transform.position.x))
    {
        fprintf(stderr, "traversal manifest changed live state\n");
        goto cleanup;
    }

    if (!test_write_file(manifest_path, "schema_version=1\n") ||
        henka_scene_set_entity_transform(scene, entity, changed_transform) !=
            HENKA_SUCCESS ||
        sandbox3d_game_authoring_load(reloader, project_root) == HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, entity, &loaded_transform) !=
            HENKA_SUCCESS ||
        !test_float_close(loaded_transform.position.x, changed_transform.position.x))
    {
        fprintf(stderr, "malformed project manifest changed live state\n");
        goto cleanup;
    }

    {
        /* Manifest syntax failures must precede scene mutation. A real saved
         * authored controller is then selected by exact document ID. */
        const char* invalid_bindings[] = {
            "player_mode=controller\nplayer_controller_id=0\nplayer_eye_height=0.6\n",
            "player_mode=controller\nplayer_controller_id=1\nplayer_eye_height=nan\n",
            "player_mode=controller\nplayer_controller_id=18446744073709551616\nplayer_eye_height=0.6\n",
            "player_mode=free_fly\nplayer_controller_id=1\n",
            "player_mode=controller\nplayer_controller_id=1\n"};
        char manifest_text[512];
        for (size_t i=0;i<sizeof(invalid_bindings)/sizeof(invalid_bindings[0]);++i)
        {
            (void)snprintf(manifest_text,sizeof(manifest_text),"schema_version=1\nstartup_scene=main.hscene\n%s",invalid_bindings[i]);
            if (!test_write_file(manifest_path,manifest_text) ||
                sandbox3d_game_authoring_load(reloader,project_root)==HENKA_SUCCESS ||
                henka_scene_get_entity_transform(scene,entity,&loaded_transform)!=HENKA_SUCCESS ||
                !test_float_close(loaded_transform.position.x,changed_transform.position.x))
                {fprintf(stderr,"invalid binding %zu failed\n",i); goto cleanup;}
        }
        (void)snprintf(manifest_text,sizeof(manifest_text),
            "schema_version=1\nstartup_scene=main.hscene\nplayer_mode=controller\nplayer_controller_id=%llu\nplayer_eye_height=0.6\n",
            (unsigned long long)document_id);
        if (!test_write_file(manifest_path,manifest_text) ||
            sandbox3d_game_authoring_load(reloader,project_root)!=HENKA_SUCCESS ||
            sandbox3d_game_authoring_start_play(reloader)==HENKA_SUCCESS ||
            sandbox3d_game_authoring_get_play_scene(reloader)!=NULL ||
            sandbox3d_game_authoring_get_play_state(reloader)!=SANDBOX3D_PLAY_SESSION_STOPPED)
            {fprintf(stderr,"non-controller acceptance failed\n"); goto cleanup;}
        henka_scene_document_object object;
        henka_scene_document_id actor;
        henka_vec3 eye;
        if (sandbox3d_game_authoring_get_object_for_entity(reloader,entity,&actor,&object)!=HENKA_SUCCESS ||
            actor!=document_id) {fprintf(stderr,"object lookup failed\n"); goto cleanup;}
        object.character_controller.enabled=true;
        object.character_controller.radius=0.45f;
        object.character_controller.half_height=0.5f;
        object.character_controller.max_speed=2.0f;
        object.character_controller.jump_speed=4.0f;
        object.character_controller.slope_limit_degrees=45.0f;
        if (sandbox3d_game_authoring_update_object_for_entity(reloader,entity,&object)!=HENKA_SUCCESS ||
            sandbox3d_game_authoring_save(reloader,project_root)!=HENKA_SUCCESS ||
            sandbox3d_game_authoring_load(reloader,project_root)!=HENKA_SUCCESS ||
            sandbox3d_game_authoring_start_play(reloader)!=HENKA_SUCCESS ||
            sandbox3d_game_authoring_get_player_eye(reloader,&actor,&eye)!=HENKA_SUCCESS ||
            actor!=document_id || !test_float_close(eye.x,authored_transform.position.x) ||
            !test_float_close(eye.y,authored_transform.position.y+0.6f) ||
            sandbox3d_game_authoring_stop_play(reloader)!=HENKA_SUCCESS ||
            !test_write_file(manifest_path,"schema_version=1\nstartup_scene=main.hscene\n"))
            {fprintf(stderr,"saved controller binding failed\n"); goto cleanup;}
    }

    if (!test_project_reopen_cycle())
    {
        fprintf(stderr, "project reopen cycle failed\n");
        goto cleanup;
    }
    if (!test_project_reopen_preserves_hierarchy_edit())
    {
        fprintf(stderr, "project reopen hierarchy edit cycle failed\n");
        goto cleanup;
    }
    if (!test_project_open_reopen_continues_authoring_mesh_edit())
    {
        fprintf(stderr, "project open/reopen authoring mesh edit cycle failed\n");
        goto cleanup;
    }
    if (!test_project_reopen_materializes_asset())
    {
        fprintf(stderr, "project asset reopen did not materialize the source\n");
        goto cleanup;
    }
    if (!test_project_reopen_materializes_primitives())
    {
        fprintf(stderr, "project primitive reopen did not materialize the sources\n");
        goto cleanup;
    }
    if (!test_project_reopen_materializes_authoring_mesh())
    {
        fprintf(stderr, "project authoring-mesh reopen did not materialize the source\n");
        goto cleanup;
    }
    if (!test_project_load_materializes_authoring_mesh_with_engine_context())
    {
        fprintf(stderr, "project load did not materialize the source with engine context\n");
        goto cleanup;
    }
    if (!test_project_scene_move_preserves_authoring_state())
    {
        fprintf(stderr, "project scene move did not preserve document state\n");
        goto cleanup;
    }
    if (!test_project_scene_move_matches_windows_path_identity())
    {
        fprintf(stderr, "project scene move did not normalize Windows path identity\n");
        goto cleanup;
    }
    if (!test_scene_move_rolls_back_manifest_commit_failure())
    {
        fprintf(stderr, "project scene move did not roll back after manifest commit failure\n");
        goto cleanup;
    }
    if (!test_scene_duplicate_transaction_is_atomic())
    {
        fprintf(stderr, "project scene duplicate transaction violated its copy contract\n");
        goto cleanup;
    }
    if (!test_scene_delete_transaction_targets_utf8_filename())
    {
        fprintf(stderr, "project scene delete did not honor UTF-8 filesystem identity\n");
        goto cleanup;
    }
    if (!test_scene_delete_transaction_removes_only_selected_file())
    {
        fprintf(stderr, "project scene delete violated its single-file contract\n");
        goto cleanup;
    }
    if (!test_game_authoring_delete_preserves_active_and_startup_state())
    {
        fprintf(stderr,
            "project scene delete damaged active or startup authoring state\n");
        goto cleanup;
    }
    if (!test_game_authoring_duplicate_preserves_live_state())
    {
        fprintf(stderr, "project scene duplicate changed active Game Authoring state\n");
        goto cleanup;
    }
    if (!test_save_rejects_manifest_failure_without_scene_mutation())
    {
        fprintf(stderr, "project save partially mutated the scene on manifest failure\n");
        goto cleanup;
    }
    if (!test_save_rolls_back_scene_when_manifest_commit_fails())
    {
        fprintf(stderr, "project save did not roll back after manifest commit failure\n");
        goto cleanup;
    }

    result = 0;

cleanup:
    if (manifest != NULL)
    {
        fclose(manifest);
    }
    remove(manifest_path);
    remove(saved_scene_path);
    sandbox3d_game_authoring_destroy(reloader);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    return result;
}

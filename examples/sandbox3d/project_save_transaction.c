/* POSIX filesystem contracts used below require their declarations when
 * compiling in strict ISO C mode, independently of caller flags. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "project_save_transaction.h"
#include "project_path.h"
#include "native_scene_metadata.h"
#include "assembly_root_recipe.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <henka/memory.h>
#include <henka/persistence.h>

#define SANDBOX3D_PROJECT_SAVE_COPY_BUFFER_BYTES 16384U
#define SANDBOX3D_PROJECT_SAVE_STAGE_ATTEMPTS 128U
#define SANDBOX3D_PROJECT_SAVE_MANIFEST_STAGE_PATH ".henka-save"
#define SANDBOX3D_PROJECT_SAVE_SCENE_STAGE_PREFIX "henka_save_scene_"
#define SANDBOX3D_PROJECT_SAVE_BACKUP_PREFIX "henka_save_backup_"

static henka_result sandbox3d_project_save_path_state(
    const char* path,
    bool* out_exists,
    bool* out_regular_file)
{
    return sandbox3d_project_path_get_file_state(
        path, out_exists, out_regular_file);
}

static henka_result sandbox3d_project_save_reserve_path(const char* path)
{
#ifdef _WIN32
    int descriptor = _open(
        path,
        _O_BINARY | _O_CREAT | _O_EXCL | _O_WRONLY,
        _S_IREAD | _S_IWRITE);
    if (descriptor < 0)
    {
        return errno == EEXIST ? HENKA_ERROR_LIMIT : HENKA_ERROR_PLATFORM;
    }
    if (_close(descriptor) != 0)
    {
        (void)remove(path);
        return HENKA_ERROR_PLATFORM;
    }
#else
    int descriptor = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (descriptor < 0)
    {
        return errno == EEXIST ? HENKA_ERROR_LIMIT : HENKA_ERROR_PLATFORM;
    }
    if (close(descriptor) != 0)
    {
        (void)remove(path);
        return HENKA_ERROR_PLATFORM;
    }
#endif
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_project_save_make_sibling_relative_path(
    const char* relative_path,
    const char* prefix,
    uint32_t token,
    const char* suffix,
    char** out_relative_path)
{
    const char* separator;
    size_t directory_length;
    size_t prefix_length;
    size_t suffix_length;
    size_t required;
    int name_length;
    char name[64];
    char* path;

    if (relative_path == NULL || prefix == NULL || suffix == NULL ||
        out_relative_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_relative_path = NULL;
    separator = strrchr(relative_path, '/');
    {
        const char* windows_separator = strrchr(relative_path, '\\');
        if (windows_separator != NULL &&
            (separator == NULL || windows_separator > separator))
        {
            separator = windows_separator;
        }
    }
    directory_length = separator == NULL
        ? 0U
        : (size_t)(separator - relative_path) + 1U;
    name_length = snprintf(name, sizeof(name), "%s%08x%s", prefix, token, suffix);
    if (name_length < 0 || (size_t)name_length >= sizeof(name))
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    prefix_length = directory_length;
    suffix_length = (size_t)name_length;
    if (prefix_length > SIZE_MAX - suffix_length - 1U)
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    required = prefix_length + suffix_length + 1U;
    path = (char*)henka_malloc(required);
    if (path == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (directory_length != 0U)
    {
        memcpy(path, relative_path, directory_length);
    }
    memcpy(path + directory_length, name, (size_t)name_length + 1U);
    *out_relative_path = path;
    return HENKA_SUCCESS;
}

static int sandbox3d_project_path_has_scene_extension(
    const char* path,
    size_t path_length)
{
    static const char suffix[] = ".hscene";
    size_t index;

    if (path == NULL || path_length <= sizeof(suffix) - 1U)
    {
        return 0;
    }
    path += path_length - (sizeof(suffix) - 1U);
    for (index = 0U; index < sizeof(suffix) - 1U; ++index)
    {
        unsigned char actual = (unsigned char)path[index];
        const unsigned char expected = (unsigned char)suffix[index];
        if (actual >= (unsigned char)'A' && actual <= (unsigned char)'Z')
        {
            actual = (unsigned char)(actual + ('a' - 'A'));
        }
        if (actual != expected)
        {
            return 0;
        }
    }
    return 1;
}

static henka_result sandbox3d_project_save_append_suffix(
    const char* path,
    const char* suffix,
    char** out_path)
{
    size_t path_length;
    size_t suffix_length;
    char* result;

    if (path == NULL || suffix == NULL || out_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_path = NULL;
    path_length = strlen(path);
    suffix_length = strlen(suffix);
    if (path_length > SIZE_MAX - suffix_length - 1U)
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    result = (char*)henka_malloc(path_length + suffix_length + 1U);
    if (result == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memcpy(result, path, path_length);
    memcpy(result + path_length, suffix, suffix_length + 1U);
    *out_path = result;
    return HENKA_SUCCESS;
}

static bool sandbox3d_project_save_paths_equal(
    const char* left,
    const char* right)
{
#ifdef _WIN32
    return left != NULL && right != NULL && _stricmp(left, right) == 0;
#else
    return left != NULL && right != NULL && strcmp(left, right) == 0;
#endif
}

static henka_result sandbox3d_project_save_reserve_scene_stage(
    const char* project_root,
    const char* scene_relative_path,
    char** out_relative_path,
    char** out_absolute_path)
{
    uint32_t token = (uint32_t)(uintptr_t)out_absolute_path ^
        (uint32_t)(uintptr_t)project_root;
    uint32_t attempt;

    if (project_root == NULL || scene_relative_path == NULL ||
        out_relative_path == NULL || out_absolute_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_relative_path = NULL;
    *out_absolute_path = NULL;
    for (attempt = 0U; attempt < SANDBOX3D_PROJECT_SAVE_STAGE_ATTEMPTS; ++attempt)
    {
        char* relative_path = NULL;
        char* absolute_path = NULL;
        char* inner_temporary_path = NULL;
        bool exists = false;
        bool regular_file = false;
        henka_result result;

        token += UINT32_C(0x9e3779b9);
        result = sandbox3d_project_save_make_sibling_relative_path(
            scene_relative_path,
            SANDBOX3D_PROJECT_SAVE_SCENE_STAGE_PREFIX,
            token,
            ".stage",
            &relative_path);
        if (result == HENKA_SUCCESS)
        {
            result = henka_path_resolve_confined(
                project_root, relative_path, &absolute_path);
        }
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_save_append_suffix(
                absolute_path, ".tmp", &inner_temporary_path);
        }
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_save_path_state(
                inner_temporary_path, &exists, &regular_file);
        }
        if (result == HENKA_SUCCESS && exists)
        {
            result = HENKA_ERROR_LIMIT;
        }
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_save_path_state(
                absolute_path, &exists, &regular_file);
            if (result == HENKA_SUCCESS && exists)
            {
                result = HENKA_ERROR_LIMIT;
            }
            if (result == HENKA_SUCCESS)
            {
                result = sandbox3d_project_save_reserve_path(absolute_path);
            }
        }
        henka_free(inner_temporary_path);
        if (result == HENKA_ERROR_LIMIT)
        {
            henka_free(absolute_path);
            henka_free(relative_path);
            continue;
        }
        if (result != HENKA_SUCCESS)
        {
            henka_free(absolute_path);
            henka_free(relative_path);
            return result;
        }
        *out_relative_path = relative_path;
        *out_absolute_path = absolute_path;
        return HENKA_SUCCESS;
    }
    return HENKA_ERROR_LIMIT;
}

static henka_result sandbox3d_project_save_reserve_backup(
    const char* project_root,
    const char* scene_relative_path,
    char** out_absolute_path)
{
    uint32_t token = (uint32_t)(uintptr_t)out_absolute_path ^
        (uint32_t)(uintptr_t)scene_relative_path;
    uint32_t attempt;

    *out_absolute_path = NULL;
    for (attempt = 0U; attempt < SANDBOX3D_PROJECT_SAVE_STAGE_ATTEMPTS; ++attempt)
    {
        char* relative_path = NULL;
        char* absolute_path = NULL;
        bool exists = false;
        bool regular_file = false;
        henka_result result;

        token += UINT32_C(0x9e3779b9);
        result = sandbox3d_project_save_make_sibling_relative_path(
            scene_relative_path,
            SANDBOX3D_PROJECT_SAVE_BACKUP_PREFIX,
            token,
            ".stage",
            &relative_path);
        if (result == HENKA_SUCCESS)
        {
            result = henka_path_resolve_confined(
                project_root, relative_path, &absolute_path);
        }
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_save_path_state(
                absolute_path, &exists, &regular_file);
        }
        if (result == HENKA_SUCCESS && exists)
        {
            result = HENKA_ERROR_LIMIT;
        }
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_save_reserve_path(absolute_path);
        }
        henka_free(relative_path);
        if (result == HENKA_ERROR_LIMIT)
        {
            henka_free(absolute_path);
            continue;
        }
        if (result != HENKA_SUCCESS)
        {
            henka_free(absolute_path);
            return result;
        }
        *out_absolute_path = absolute_path;
        return HENKA_SUCCESS;
    }
    return HENKA_ERROR_LIMIT;
}

static henka_result sandbox3d_project_save_copy_file(
    const char* source_path,
    const char* reserved_destination_path)
{
    FILE* source = NULL;
    FILE* destination = NULL;
    unsigned char buffer[SANDBOX3D_PROJECT_SAVE_COPY_BUFFER_BYTES];
    henka_result result = HENKA_SUCCESS;

#ifdef _WIN32
    if (fopen_s(&source, source_path, "rb") != 0 || source == NULL ||
        fopen_s(&destination, reserved_destination_path, "wb") != 0 ||
        destination == NULL)
#else
    source = fopen(source_path, "rb");
    destination = source == NULL ? NULL : fopen(reserved_destination_path, "wb");
    if (source == NULL || destination == NULL)
#endif
    {
        result = HENKA_ERROR_PLATFORM;
    }
    while (result == HENKA_SUCCESS)
    {
        size_t bytes_read = fread(buffer, 1U, sizeof(buffer), source);
        if (bytes_read != 0U && fwrite(buffer, 1U, bytes_read, destination) != bytes_read)
        {
            result = HENKA_ERROR_PLATFORM;
        }
        if (bytes_read < sizeof(buffer))
        {
            if (ferror(source)) result = HENKA_ERROR_PLATFORM;
            break;
        }
    }
    if (destination != NULL && fflush(destination) != 0)
    {
        result = HENKA_ERROR_PLATFORM;
    }
    if (destination != NULL && result == HENKA_SUCCESS)
    {
#ifdef _WIN32
        if (_commit(_fileno(destination)) != 0)
#else
        if (fsync(fileno(destination)) != 0)
#endif
        {
            result = HENKA_ERROR_PLATFORM;
        }
    }
    if (destination != NULL && fclose(destination) != 0)
    {
        result = HENKA_ERROR_PLATFORM;
    }
    if (source != NULL && fclose(source) != 0)
    {
        result = HENKA_ERROR_PLATFORM;
    }
    if (result != HENKA_SUCCESS)
    {
        (void)remove(reserved_destination_path);
    }
    return result;
}

static henka_result sandbox3d_project_save_restore_scene(
    const char* scene_path,
    const char* backup_path,
    bool had_previous_scene)
{
    if (had_previous_scene)
    {
        return henka_file_atomic_replace(backup_path, scene_path);
    }
    if (remove(scene_path) != 0 && errno != ENOENT)
    {
        return HENKA_ERROR_PLATFORM;
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_project_save_transaction_internal(
    const henka_scene_document* candidate_scene,
    const henka_settings* candidate_manifest,
    const char* project_root,
    const char* scene_relative_path,
    const char* manifest_relative_path,
    bool allow_scene_replace,
    bool* out_scene_may_reference_new_sources)
{
    char* scene_path = NULL;
    char* scene_stage_relative = NULL;
    char* scene_stage_path = NULL;
    char* scene_backup_path = NULL;
    char* manifest_path = NULL;
    char* manifest_stage_path = NULL;
    char* manifest_stage_inner_temp = NULL;
    bool scene_exists = false;
    bool scene_regular = false;
    bool manifest_exists = false;
    bool manifest_regular = false;
    bool manifest_stage_reserved = false;
    bool scene_backup_ready = false;
    bool scene_published = false;
    bool preserve_backup = false;
    henka_result result;

    if (out_scene_may_reference_new_sources != NULL)
        *out_scene_may_reference_new_sources = false;
    if (candidate_scene == NULL || candidate_manifest == NULL ||
        project_root == NULL || project_root[0] == '\0' ||
        scene_relative_path == NULL ||
        scene_relative_path[0] == '\0' || manifest_relative_path == NULL ||
        manifest_relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_path_resolve_confined(
        project_root, scene_relative_path, &scene_path);
    if (result == HENKA_SUCCESS)
    {
        result = henka_path_resolve_confined(
            project_root, manifest_relative_path, &manifest_path);
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_project_save_paths_equal(scene_path, manifest_path))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    result = sandbox3d_project_save_path_state(
        scene_path, &scene_exists, &scene_regular);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (scene_exists && !scene_regular)
    {
        result = HENKA_ERROR_PLATFORM;
        goto cleanup;
    }
    if (scene_exists && !allow_scene_replace)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    result = henka_path_ensure_parent_directory(scene_path);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    result = sandbox3d_project_save_reserve_scene_stage(
        project_root,
        scene_relative_path,
        &scene_stage_relative,
        &scene_stage_path);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_save_file(
            candidate_scene, project_root, scene_stage_relative);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_path_resolve_confined(
            project_root,
            SANDBOX3D_PROJECT_SAVE_MANIFEST_STAGE_PATH,
            &manifest_stage_path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_save_append_suffix(
            manifest_stage_path, ".henka-tmp",
            &manifest_stage_inner_temp);
    }
    if (result == HENKA_SUCCESS &&
        (sandbox3d_project_save_paths_equal(scene_path, manifest_stage_path) ||
         sandbox3d_project_save_paths_equal(scene_path, manifest_stage_inner_temp) ||
         sandbox3d_project_save_paths_equal(scene_stage_path, manifest_path) ||
         sandbox3d_project_save_paths_equal(scene_stage_path, manifest_stage_path) ||
         sandbox3d_project_save_paths_equal(scene_stage_path, manifest_stage_inner_temp)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        bool exists = false;
        bool regular = false;
        result = sandbox3d_project_save_path_state(
            manifest_stage_inner_temp, &exists, &regular);
        if (result == HENKA_SUCCESS && exists)
        {
            result = HENKA_ERROR_PLATFORM;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_save_reserve_path(manifest_stage_path);
        manifest_stage_reserved = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_save_file(candidate_manifest, manifest_stage_path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_save_path_state(
            scene_path, &scene_exists, &scene_regular);
    }
    if (result == HENKA_SUCCESS && scene_exists && !scene_regular)
    {
        result = HENKA_ERROR_PLATFORM;
    }
    if (result == HENKA_SUCCESS && scene_exists && !allow_scene_replace)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_save_path_state(
            manifest_path, &manifest_exists, &manifest_regular);
    }
    if (result == HENKA_SUCCESS && manifest_exists && !manifest_regular)
    {
        result = HENKA_ERROR_PLATFORM;
    }
    if (result == HENKA_SUCCESS && scene_exists)
    {
        result = sandbox3d_project_save_reserve_backup(
            project_root, scene_relative_path, &scene_backup_path);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_save_copy_file(
                scene_path, scene_backup_path);
        }
        if (result == HENKA_SUCCESS)
        {
            scene_backup_ready = true;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_file_atomic_replace(scene_stage_path, scene_path);
        scene_published = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_file_atomic_replace(manifest_stage_path, manifest_path);
    }
    if (result != HENKA_SUCCESS && scene_published)
    {
        henka_result rollback_result = sandbox3d_project_save_restore_scene(
            scene_path, scene_backup_path, scene_exists);
        if (rollback_result == HENKA_SUCCESS)
        {
            scene_published = false;
        }
        else
        {
            preserve_backup = scene_backup_ready;
            if (scene_backup_ready)
            {
                (void)fprintf(
                    stderr,
                    "Project save failed and scene rollback could not complete; the previous scene is retained at '%s'.\n",
                    scene_backup_path);
            }
            else
            {
                (void)fprintf(
                    stderr,
                    "Project save failed and the new scene could not be removed; the scene file remains at '%s'.\n",
                    scene_path);
            }
        }
    }

cleanup:
    if (scene_stage_path != NULL) (void)remove(scene_stage_path);
    if (manifest_stage_reserved) (void)remove(manifest_stage_path);
    if (scene_backup_path != NULL && !preserve_backup)
    {
        (void)remove(scene_backup_path);
    }
    if (out_scene_may_reference_new_sources != NULL)
        *out_scene_may_reference_new_sources = scene_published;
    henka_free(scene_path);
    henka_free(scene_stage_relative);
    henka_free(scene_stage_path);
    henka_free(scene_backup_path);
    henka_free(manifest_path);
    henka_free(manifest_stage_path);
    henka_free(manifest_stage_inner_temp);
    return result;
}

henka_result sandbox3d_project_save_transaction(
    const henka_scene_document* candidate_scene,
    const henka_settings* candidate_manifest,
    const char* project_root,
    const char* scene_relative_path,
    const char* manifest_relative_path,
    bool allow_scene_replace)
{
    return sandbox3d_project_save_transaction_internal(candidate_scene,
        candidate_manifest, project_root, scene_relative_path,
        manifest_relative_path, allow_scene_replace, NULL);
}

typedef struct sandbox3d_native_geometry_generation
{
    char* path;
    char* metadata_path;
    henka_scene_document_id id;
    char relative[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char metadata_relative[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    sandbox3d_project_file_identity identity,metadata_identity;
    bool owned,metadata_owned;
} sandbox3d_native_geometry_generation;

struct sandbox3d_project_native_geometry_stage
{
    sandbox3d_native_geometry_generation* generations;
    size_t count;
    size_t references;
    sandbox3d_assembly_root_recipe assembly;
    henka_authoring_mesh* assembly_first;
    henka_authoring_mesh* assembly_second;
    char assembly_first_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char assembly_second_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    bool publication_attempted;
    bool retain_files;
    char root[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char scene[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char manifest[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
};

void sandbox3d_project_destroy_native_geometry_stage(
    sandbox3d_project_native_geometry_stage* stage)
{
    if (!stage) return;
    if (stage->references>1U) {--stage->references;return;}
    if (stage->generations)
    {
        for (size_t i=0; i<stage->count; ++i)
        {
            sandbox3d_native_geometry_generation* g=&stage->generations[i];
            if (!stage->retain_files && g->owned &&
                sandbox3d_project_path_remove_file_if_identity_matches(g->path,&g->identity)!=HENKA_SUCCESS)
                (void)fprintf(stderr,"Unpublished native generation retained after cleanup refusal.\n");
            if (!stage->retain_files && g->metadata_owned &&
                sandbox3d_project_path_remove_file_if_identity_matches(g->metadata_path,&g->metadata_identity)!=HENKA_SUCCESS)
                (void)fprintf(stderr,"Unpublished native metadata generation retained after cleanup refusal.\n");
            henka_free(g->metadata_path);
            henka_free(g->path);
        }
        henka_free(stage->generations);
    }
    sandbox3d_assembly_root_recipe_destroy(&stage->assembly);
    henka_authoring_mesh_destroy(stage->assembly_first);
    henka_authoring_mesh_destroy(stage->assembly_second);
    henka_free(stage);
}

/* A generation is owned only after no-clobber publication and identity capture.
 * Existing paths are never overwritten. A failed identity lookup leaves the
 * new file intact rather than claiming authority to remove a replacement. */
static henka_result sandbox3d_project_stage_native_file(
    const char* root,const char* scene_path,const char* manifest_path,
    const henka_authoring_mesh* mesh,const henka_settings* metadata,uint32_t* token,
    char** out_absolute,sandbox3d_project_file_identity* identity,bool* owned,
    char out_relative[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES])
{
    for (uint32_t attempt = 0U; attempt < SANDBOX3D_PROJECT_SAVE_STAGE_ATTEMPTS; ++attempt)
    {
        char* relative = NULL;
        char* absolute = NULL;
        bool exists = false, regular = false;
        *token += UINT32_C(0x9e3779b9);
        henka_result r = sandbox3d_project_save_make_sibling_relative_path(
            scene_path, "henka_native_", *token, mesh ? ".hams" : ".hmeta", &relative);
        if (r == HENKA_SUCCESS && strlen(relative) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
            r = HENKA_ERROR_LIMIT;
        if (r == HENKA_SUCCESS)
            r = sandbox3d_project_path_validate_no_reparse_ancestors(root, relative);
        if (r == HENKA_SUCCESS)
            r = henka_path_resolve_confined(root, relative, &absolute);
        if (r == HENKA_SUCCESS)
            r = sandbox3d_project_path_validate_distinct_destinations(absolute, manifest_path);
        if (r == HENKA_SUCCESS)
            r = sandbox3d_project_path_get_file_state(absolute, &exists, &regular);
        if (r == HENKA_SUCCESS && exists)
        {
            henka_free(absolute); henka_free(relative);
            continue;
        }
        if (r == HENKA_SUCCESS)
            r = mesh ? henka_authoring_mesh_save_file_new(mesh, absolute) :
                henka_settings_save_file_new(metadata,absolute);
        if (r == HENKA_SUCCESS)
        {
            r = sandbox3d_project_path_get_file_identity(absolute,identity);
            *owned = r == HENKA_SUCCESS;
            if (*owned)
            {
                *out_absolute=absolute;
                absolute=NULL;
                memcpy(out_relative,relative,strlen(relative)+1U);
            }
        }
        henka_free(absolute); henka_free(relative);
        return r;
    }
    return HENKA_ERROR_LIMIT;
}

bool sandbox3d_project_native_geometry_import_source_supported(
    const henka_scene_document_object* object)
{
    if (!object || object->source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        object->source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_MESH ||
        object->sprite2d.enabled || object->tilemap2d.enabled) return false;
    const size_t length = strlen(object->source.path);
    if (length <= 4U) return false;
    const char* suffix = object->source.path + length - 4U;
    return suffix[0] == '.' && (suffix[1]=='o' || suffix[1]=='O') &&
        (suffix[2]=='b' || suffix[2]=='B') && (suffix[3]=='j' || suffix[3]=='J');
}

static henka_result sandbox3d_project_assembly_operand(
    const henka_scene_document* document,const char* root,henka_scene_document_id id,
    char identity[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES],henka_authoring_mesh** expected,bool capture)
{
    henka_scene_document_object object;
    henka_result r=henka_scene_document_get_object(document,id,&object);
    if (r!=HENKA_SUCCESS) return r;
    if (object.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        object.source.native_metadata_path[0] || (!capture && strcmp(identity,object.source.path)))
        return HENKA_ERROR_INVALID_STATE;
    char* path=NULL;bool matches=false;
    r=henka_path_resolve_confined_file(root,object.source.path,false,&path);
    if(r==HENKA_SUCCESS && capture)
    {
        r=henka_authoring_mesh_load_file_new(path,expected);
        if(r==HENKA_SUCCESS) memcpy(identity,object.source.path,strlen(object.source.path)+1U);
    }
    else if(r==HENKA_SUCCESS)
    {
        r=henka_authoring_mesh_matches_file(*expected,path,&matches);
        if(r==HENKA_SUCCESS && !matches) r=HENKA_ERROR_INVALID_STATE;
    }
    henka_free(path);return r;
}

static henka_result sandbox3d_project_verify_staged_assembly(
    sandbox3d_project_native_geometry_stage* stage,const henka_scene_document* prepared)
{
    if(!stage->assembly.root) return HENKA_SUCCESS;
    henka_result r=sandbox3d_project_assembly_operand(prepared,stage->root,stage->assembly.first,
        stage->assembly_first_path,&stage->assembly_first,false);
    if(r==HENKA_SUCCESS) r=sandbox3d_project_assembly_operand(prepared,stage->root,stage->assembly.second,
        stage->assembly_second_path,&stage->assembly_second,false);
    henka_authoring_mesh* evaluated=NULL;
    if(r==HENKA_SUCCESS) r=sandbox3d_assembly_root_evaluate_saved(prepared,stage->root,&stage->assembly,true,&evaluated);
    henka_authoring_mesh_destroy(evaluated);
    return r;
}

static henka_result sandbox3d_project_prepare_native_geometry_internal(
    const henka_scene_document* candidate_scene,
    const char* project_root, const char* scene_relative_path,
    const char* manifest_relative_path,
    const sandbox3d_project_native_geometry* sources, size_t source_count,
    bool explicit_assembly,
    henka_scene_document** out_prepared_scene,
    sandbox3d_project_native_geometry_stage** out_stage)
{
    henka_scene_document* prepared = NULL;
    sandbox3d_project_native_geometry_stage* stage = NULL;
    char* manifest_path = NULL;
    char* scene_path = NULL;
    uint32_t token = (uint32_t)(uintptr_t)out_prepared_scene;
    henka_result r = HENKA_SUCCESS;
    if (!out_prepared_scene || *out_prepared_scene || !out_stage || *out_stage || !candidate_scene ||
        !project_root || !scene_relative_path || !manifest_relative_path ||
        strlen(project_root)>=HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
        strlen(scene_relative_path)>=HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
        strlen(manifest_relative_path)>=HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
        !sandbox3d_project_path_has_scene_extension(scene_relative_path,strlen(scene_relative_path)) ||
        (source_count && !sources) || source_count>henka_scene_document_get_object_count(candidate_scene) ||
        source_count>SIZE_MAX/sizeof(sandbox3d_native_geometry_generation))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (explicit_assembly && (source_count!=1U || !sources[0].metadata)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0; i<source_count; ++i)
    {
        henka_scene_document_object object;
        if (!sources[i].mesh ||
            henka_scene_document_get_object(candidate_scene,sources[i].id,&object)!=HENKA_SUCCESS ||
            (object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_ASSET &&
                (!sources[i].imported_asset_mesh ||
                 !sandbox3d_project_native_geometry_import_source_supported(&object))) ||
            object.sprite2d.enabled || object.tilemap2d.enabled ||
            (object.source.native_metadata_path[0] && !sources[i].metadata))
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (explicit_assembly)
        {
            sandbox3d_assembly_root_recipe recipe={0};
            r=sandbox3d_assembly_root_metadata_read(sources[i].metadata,&recipe);
            if(r==HENKA_SUCCESS && recipe.root!=sources[i].id) r=HENKA_ERROR_INVALID_STATE;
            sandbox3d_assembly_root_recipe_destroy(&recipe);
            if(r!=HENKA_SUCCESS) return r;
        }
        else if (sources[i].metadata)
        {
            sandbox3d_native_scene_metadata decoded={0};
            r=sandbox3d_scene_metadata_decode_mesh(sources[i].metadata,sources[i].mesh,&decoded);
            if (r==HENKA_SUCCESS) r=sandbox3d_scene_metadata_validate_renderer(&decoded,&object.renderer);
            if (r==HENKA_SUCCESS) r=sandbox3d_scene_metadata_validate_material_file(project_root,&decoded,&object.renderer);
            if (r==HENKA_SUCCESS && object.physics.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
                r=sandbox3d_scene_metadata_validate_static_triangle(sources[i].metadata,&decoded);
            sandbox3d_scene_metadata_destroy(&decoded);
            if (r!=HENKA_SUCCESS) return r;
        }
        else
        {
            const sandbox3d_native_scene_metadata empty={0};
            r=sandbox3d_scene_metadata_validate_renderer(&empty,&object.renderer);
            if (r!=HENKA_SUCCESS) return r;
        }
        for (size_t j=0; j<i; ++j)
            if (sources[j].id==sources[i].id) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    r=sandbox3d_project_path_prepare_parent_directory(project_root,scene_relative_path);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_no_reparse_ancestors(project_root,manifest_relative_path);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(project_root,manifest_relative_path,&manifest_path);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(project_root,scene_relative_path,&scene_path);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_distinct_destinations(scene_path,manifest_path);
    if (r==HENKA_SUCCESS) r=henka_scene_document_create(&prepared);
    if (r==HENKA_SUCCESS) r=henka_scene_document_copy(prepared,candidate_scene);
    if (r==HENKA_SUCCESS)
    {
        stage=henka_calloc(1,sizeof(*stage));
        if (!stage) r=HENKA_ERROR_OUT_OF_MEMORY;
        else stage->references=1U;
    }
    if (r==HENKA_SUCCESS)
    {
        memcpy(stage->root,project_root,strlen(project_root)+1U);
        memcpy(stage->scene,scene_relative_path,strlen(scene_relative_path)+1U);
        memcpy(stage->manifest,manifest_relative_path,strlen(manifest_relative_path)+1U);
        stage->count=source_count;
        if (source_count)
        {
            stage->generations=henka_calloc(source_count,sizeof(*stage->generations));
            if (!stage->generations) r=HENKA_ERROR_OUT_OF_MEMORY;
        }
    }
    for (size_t i=0; i<source_count && r==HENKA_SUCCESS; ++i)
    {
        henka_scene_document_object object;
        sandbox3d_native_geometry_generation* g=&stage->generations[i];
        r=henka_scene_document_get_object(prepared,sources[i].id,&object);
        if (r==HENKA_SUCCESS) r=sandbox3d_project_stage_native_file(project_root,scene_relative_path,manifest_path,
            sources[i].mesh,NULL,&token,&g->path,&g->identity,&g->owned,g->relative);
        if (r==HENKA_SUCCESS && sources[i].metadata)
            r=sandbox3d_project_stage_native_file(project_root,scene_relative_path,manifest_path,
                NULL,sources[i].metadata,&token,&g->metadata_path,&g->metadata_identity,&g->metadata_owned,g->metadata_relative);
        if (r==HENKA_SUCCESS)
        {
            g->id=sources[i].id;
            object.source=henka_scene_document_object_default().source;
            object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
            memcpy(object.source.path,g->relative,strlen(g->relative)+1U);
            memcpy(object.source.native_metadata_path,g->metadata_relative,strlen(g->metadata_relative)+1U);
            r=henka_scene_document_set_object(prepared,&object);
        }
    }
    if (r==HENKA_SUCCESS) r=henka_scene_document_validate(prepared);
    if (r==HENKA_SUCCESS && explicit_assembly)
    {
        r=sandbox3d_assembly_root_metadata_read(sources[0].metadata,&stage->assembly);
        if(r==HENKA_SUCCESS) r=sandbox3d_project_assembly_operand(prepared,stage->root,stage->assembly.first,
            stage->assembly_first_path,&stage->assembly_first,true);
        if(r==HENKA_SUCCESS) r=sandbox3d_project_assembly_operand(prepared,stage->root,stage->assembly.second,
            stage->assembly_second_path,&stage->assembly_second,true);
        if(r==HENKA_SUCCESS) r=sandbox3d_project_verify_staged_assembly(stage,prepared);
    }

    if (r==HENKA_SUCCESS)
    {
        *out_prepared_scene=prepared; prepared=NULL;
        *out_stage=stage; stage=NULL;
    }
    henka_free(scene_path); henka_free(manifest_path);
    henka_scene_document_destroy(prepared);
    sandbox3d_project_destroy_native_geometry_stage(stage);
    return r;
}

henka_result sandbox3d_project_prepare_native_geometry(
    const henka_scene_document* candidate_scene,const char* project_root,
    const char* scene_relative_path,const char* manifest_relative_path,
    const sandbox3d_project_native_geometry* sources,size_t source_count,
    henka_scene_document** out_prepared_scene,sandbox3d_project_native_geometry_stage** out_stage)
{
    return sandbox3d_project_prepare_native_geometry_internal(candidate_scene,project_root,
        scene_relative_path,manifest_relative_path,sources,source_count,false,out_prepared_scene,out_stage);
}
henka_result sandbox3d_project_prepare_assembly_geometry(
    const henka_scene_document* candidate_scene,const char* project_root,
    const char* scene_relative_path,const char* manifest_relative_path,
    const sandbox3d_project_native_geometry* source,
    henka_scene_document** out_prepared_scene,sandbox3d_project_native_geometry_stage** out_stage)
{
    return sandbox3d_project_prepare_native_geometry_internal(candidate_scene,project_root,
        scene_relative_path,manifest_relative_path,source,1U,true,out_prepared_scene,out_stage);
}

static henka_result sandbox3d_project_verify_native_geometry_stage(
    sandbox3d_project_native_geometry_stage* stage,
    const henka_scene_document* prepared_scene,
    bool require_unpublished)
{
    if (!stage || !prepared_scene || (require_unpublished && stage->publication_attempted))
        return HENKA_ERROR_INVALID_ARGUMENT;
    /* Detect mismatched or replaced generations before publication. A scene
     * swap may change the container pointer but not the prepared identities. */
    for (size_t i=0; i<stage->count; ++i)
    {
        const sandbox3d_native_geometry_generation* g=&stage->generations[i];
        sandbox3d_project_file_identity observed={0};
        henka_scene_document_object object;
        if (!g->owned || henka_scene_document_get_object(prepared_scene,g->id,&object)!=HENKA_SUCCESS ||
            object.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH || strcmp(object.source.path,g->relative)!=0 ||
            sandbox3d_project_path_get_file_identity(g->path,&observed)!=HENKA_SUCCESS ||
            observed.file_id!=g->identity.file_id || observed.volume_id!=g->identity.volume_id ||
            strcmp(object.source.native_metadata_path,g->metadata_relative)!=0)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (g->metadata_owned &&
            (sandbox3d_project_path_get_file_identity(g->metadata_path,&observed)!=HENKA_SUCCESS ||
             observed.file_id!=g->metadata_identity.file_id || observed.volume_id!=g->metadata_identity.volume_id))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_result assembly_verification=sandbox3d_project_verify_staged_assembly(stage,prepared_scene);
    if(assembly_verification!=HENKA_SUCCESS) return assembly_verification;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_project_native_geometry_stage_retain(sandbox3d_project_native_geometry_stage* stage)
{
    if (!stage || !stage->references || stage->references==SIZE_MAX) return HENKA_ERROR_INVALID_STATE;
    ++stage->references;return HENKA_SUCCESS;
}
henka_scene_document_id sandbox3d_project_native_geometry_stage_assembly_root(
    const sandbox3d_project_native_geometry_stage* stage)
{return stage?stage->assembly.root:0;}
bool sandbox3d_project_native_geometry_stage_is_pending(const sandbox3d_project_native_geometry_stage* stage)
{return stage && !stage->publication_attempted;}

henka_result sandbox3d_project_publish_native_geometry_batch(
    sandbox3d_project_native_geometry_stage* const* stages,size_t count,
    const henka_scene_document* prepared_scene,const henka_settings* manifest,bool allow_scene_replace)
{
    if(!stages || !count || !stages[0] || !prepared_scene || !manifest) return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0U;i<count;++i)
    {
        const sandbox3d_project_native_geometry_stage* stage=stages[i];
        if(!stage || strcmp(stage->root,stages[0]->root) || strcmp(stage->scene,stages[0]->scene) ||
            strcmp(stage->manifest,stages[0]->manifest)) return HENKA_ERROR_INVALID_STATE;
        for(size_t j=0U;j<i;++j) if(stages[j]==stage) return HENKA_ERROR_INVALID_ARGUMENT;
        henka_result r=sandbox3d_project_verify_native_geometry_stage(stages[i],prepared_scene,true);
        if(r!=HENKA_SUCCESS) return r;
    }
    bool retain=false;
    henka_result r=sandbox3d_project_save_transaction_internal(prepared_scene,manifest,
        stages[0]->root,stages[0]->scene,stages[0]->manifest,allow_scene_replace,&retain);
    for(size_t i=0U;i<count;++i)
    {
        /* A verified rollback leaves every stage retryable. A potentially
         * referenced generation survives even failed publication. */
        stages[i]->publication_attempted=r==HENKA_SUCCESS || retain;
        stages[i]->retain_files=r==HENKA_SUCCESS || retain;
    }
    return r;
}

henka_result sandbox3d_project_publish_native_geometry(
    sandbox3d_project_native_geometry_stage* stage,const henka_scene_document* prepared_scene,
    const henka_settings* candidate_manifest,bool allow_scene_replace)
{
    return sandbox3d_project_publish_native_geometry_batch(&stage,1U,prepared_scene,candidate_manifest,allow_scene_replace);
}

henka_result sandbox3d_project_save_native_geometry_transaction(
    const henka_scene_document* candidate_scene,
    const henka_settings* candidate_manifest,
    const char* project_root,
    const char* scene_relative_path,
    const char* manifest_relative_path,
    bool allow_scene_replace,
    const sandbox3d_project_native_geometry* sources,
    size_t source_count,
    henka_scene_document** out_saved_scene)
{
    if (!out_saved_scene || *out_saved_scene || !candidate_manifest) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_document* prepared=NULL;
    sandbox3d_project_native_geometry_stage* stage=NULL;
    henka_result r=sandbox3d_project_prepare_native_geometry(candidate_scene,project_root,scene_relative_path,
        manifest_relative_path,sources,source_count,&prepared,&stage);
    if (r==HENKA_SUCCESS)
        r=sandbox3d_project_publish_native_geometry(stage,prepared,candidate_manifest,allow_scene_replace);
    if (r==HENKA_SUCCESS){*out_saved_scene=prepared; prepared=NULL;}
    sandbox3d_project_destroy_native_geometry_stage(stage);
    henka_scene_document_destroy(prepared);
    return r;
}


henka_result sandbox3d_project_move_scene_transaction(
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path,
    const char* manifest_relative_path,
    const henka_settings* candidate_manifest)
{
    char* source_path = NULL;
    char* destination_path = NULL;
    char* manifest_path = NULL;
    char* manifest_stage_path = NULL;
    char* manifest_stage_inner_temp = NULL;
    bool source_exists = false;
    bool source_regular = false;
    bool destination_exists = false;
    bool destination_regular = false;
    bool manifest_exists = false;
    bool manifest_regular = false;
    bool manifest_stage_reserved = false;
    bool source_moved = false;
    henka_result result;

    if (project_root == NULL || project_root[0] == '\0' ||
        source_relative_path == NULL || source_relative_path[0] == '\0' ||
        destination_relative_path == NULL ||
        destination_relative_path[0] == '\0' ||
        ((manifest_relative_path == NULL) != (candidate_manifest == NULL)) ||
        (manifest_relative_path != NULL && manifest_relative_path[0] == '\0'))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = sandbox3d_project_path_validate_no_reparse_ancestors(
        project_root, source_relative_path);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_path_validate_no_reparse_ancestors(
            project_root, destination_relative_path);
    }
    if (result == HENKA_SUCCESS && manifest_relative_path != NULL)
    {
        result = sandbox3d_project_path_validate_no_reparse_ancestors(
            project_root, manifest_relative_path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_path_resolve_confined(
            project_root, source_relative_path, &source_path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_path_resolve_confined(
            project_root, destination_relative_path, &destination_path);
    }
    if (result == HENKA_SUCCESS && manifest_relative_path != NULL)
    {
        result = henka_path_resolve_confined(
            project_root, manifest_relative_path, &manifest_path);
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_project_save_paths_equal(source_path, destination_path) ||
        (manifest_path != NULL &&
         (sandbox3d_project_save_paths_equal(source_path, manifest_path) ||
          sandbox3d_project_save_paths_equal(destination_path, manifest_path))))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    result = sandbox3d_project_save_path_state(
        source_path, &source_exists, &source_regular);
    if (result == HENKA_SUCCESS && (!source_exists || !source_regular))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_save_path_state(
            destination_path, &destination_exists, &destination_regular);
    }
    if (result == HENKA_SUCCESS && destination_exists)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS && manifest_path != NULL)
    {
        result = sandbox3d_project_save_path_state(
            manifest_path, &manifest_exists, &manifest_regular);
        if (result == HENKA_SUCCESS && manifest_exists && !manifest_regular)
        {
            result = HENKA_ERROR_PLATFORM;
        }
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    if (candidate_manifest != NULL)
    {
        result = henka_path_resolve_confined(
            project_root, SANDBOX3D_PROJECT_SAVE_MANIFEST_STAGE_PATH,
            &manifest_stage_path);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_save_append_suffix(
                manifest_stage_path, ".henka-tmp",
                &manifest_stage_inner_temp);
        }
        if (result == HENKA_SUCCESS &&
            (sandbox3d_project_save_paths_equal(
                 manifest_stage_path, source_path) ||
             sandbox3d_project_save_paths_equal(
                 manifest_stage_path, destination_path) ||
             sandbox3d_project_save_paths_equal(
                 manifest_stage_path, manifest_path) ||
             sandbox3d_project_save_paths_equal(
                 manifest_stage_inner_temp, source_path) ||
             sandbox3d_project_save_paths_equal(
                 manifest_stage_inner_temp, destination_path) ||
             sandbox3d_project_save_paths_equal(
                 manifest_stage_inner_temp, manifest_path)))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (result == HENKA_SUCCESS)
        {
            bool exists = false;
            bool regular = false;
            result = sandbox3d_project_save_path_state(
                manifest_stage_inner_temp, &exists, &regular);
            if (result == HENKA_SUCCESS && exists)
            {
                result = HENKA_ERROR_PLATFORM;
            }
        }
        if (result == HENKA_SUCCESS)
        {
            bool exists = false;
            bool regular = false;
            result = sandbox3d_project_save_path_state(
                manifest_stage_path, &exists, &regular);
            if (result == HENKA_SUCCESS && exists)
            {
                result = HENKA_ERROR_LIMIT;
            }
        }
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_save_reserve_path(
                manifest_stage_path);
            manifest_stage_reserved = result == HENKA_SUCCESS;
        }
        if (result == HENKA_SUCCESS)
        {
            result = henka_settings_save_file(
                candidate_manifest, manifest_stage_path);
        }
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }

    /* Recheck both endpoints immediately before the no-replace operation. */
    result = sandbox3d_project_save_path_state(
        source_path, &source_exists, &source_regular);
    if (result == HENKA_SUCCESS && (!source_exists || !source_regular))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_save_path_state(
            destination_path, &destination_exists, &destination_regular);
    }
    if (result == HENKA_SUCCESS && destination_exists)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS && manifest_path != NULL)
    {
        result = sandbox3d_project_save_path_state(
            manifest_path, &manifest_exists, &manifest_regular);
        if (result == HENKA_SUCCESS && manifest_exists && !manifest_regular)
        {
            result = HENKA_ERROR_PLATFORM;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_path_move_no_replace(
            source_path, destination_path);
        source_moved = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS && candidate_manifest != NULL)
    {
        result = henka_file_atomic_replace(
            manifest_stage_path, manifest_path);
        if (result == HENKA_SUCCESS)
        {
            manifest_stage_reserved = false;
        }
    }
    if (result != HENKA_SUCCESS && source_moved)
    {
        const henka_result rollback_result =
            sandbox3d_project_path_move_no_replace(
                destination_path, source_path);
        if (rollback_result == HENKA_SUCCESS)
        {
            source_moved = false;
        }
        else
        {
            (void)fprintf(stderr,
                "Scene move failed after relocation; source recovery failed. The scene remains at '%s'.\n",
                destination_path);
        }
    }

cleanup:
    if (manifest_stage_reserved)
    {
        (void)remove(manifest_stage_path);
    }
    henka_free(source_path);
    henka_free(destination_path);
    henka_free(manifest_path);
    henka_free(manifest_stage_path);
    henka_free(manifest_stage_inner_temp);
    return result;
}

henka_result sandbox3d_project_duplicate_scene_transaction(
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path)
{
    char* source_path = NULL;
    char* destination_path = NULL;
    char* stage_relative_path = NULL;
    char* stage_path = NULL;
    bool source_exists = false;
    bool source_regular = false;
    bool destination_exists = false;
    bool destination_regular = false;
    bool stage_reserved = false;
    henka_result result;

    if (project_root == NULL || project_root[0] == '\0' ||
        source_relative_path == NULL || source_relative_path[0] == '\0' ||
        destination_relative_path == NULL ||
        destination_relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = sandbox3d_project_path_validate_no_reparse_ancestors(
        project_root, source_relative_path);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_path_validate_no_reparse_ancestors(
            project_root, destination_relative_path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_path_resolve_confined(
            project_root, source_relative_path, &source_path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_path_resolve_confined(
            project_root, destination_relative_path, &destination_path);
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_project_save_paths_equal(source_path, destination_path))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    result = sandbox3d_project_save_path_state(
        source_path, &source_exists, &source_regular);
    if (result == HENKA_SUCCESS && (!source_exists || !source_regular))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_save_path_state(
            destination_path, &destination_exists, &destination_regular);
    }
    if (result == HENKA_SUCCESS && destination_exists)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    result = sandbox3d_project_save_reserve_scene_stage(
        project_root,
        destination_relative_path,
        &stage_relative_path,
        &stage_path);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    stage_reserved = true;
    if (sandbox3d_project_save_paths_equal(stage_path, source_path) ||
        sandbox3d_project_save_paths_equal(stage_path, destination_path))
    {
        result = HENKA_ERROR_INVALID_STATE;
        goto cleanup;
    }

    result = sandbox3d_project_save_copy_file(source_path, stage_path);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    /* Recheck the source and destination immediately before publication. */
    result = sandbox3d_project_save_path_state(
        source_path, &source_exists, &source_regular);
    if (result == HENKA_SUCCESS && (!source_exists || !source_regular))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_save_path_state(
            destination_path, &destination_exists, &destination_regular);
    }
    if (result == HENKA_SUCCESS && destination_exists)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_path_move_no_replace(
            stage_path, destination_path);
        if (result == HENKA_SUCCESS)
        {
            stage_reserved = false;
        }
    }

cleanup:
    if (stage_reserved)
    {
        (void)remove(stage_path);
    }
    henka_free(source_path);
    henka_free(destination_path);
    henka_free(stage_relative_path);
    henka_free(stage_path);
    return result;
}

henka_result sandbox3d_project_delete_scene_transaction(
    const char* project_root,
    const char* scene_relative_path,
    const sandbox3d_project_file_identity* expected_identity)
{
    char* scene_path = NULL;
    const size_t path_length = scene_relative_path != NULL
        ? strlen(scene_relative_path)
        : 0U;
    bool scene_exists = false;
    bool scene_regular = false;
    henka_result result;

    if (project_root == NULL || project_root[0] == '\0' ||
        scene_relative_path == NULL || expected_identity == NULL ||
        !sandbox3d_project_path_has_scene_extension(
            scene_relative_path, path_length))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = sandbox3d_project_path_validate_no_reparse_ancestors(
        project_root, scene_relative_path);
    if (result == HENKA_SUCCESS)
    {
        result = henka_path_resolve_confined(
            project_root, scene_relative_path, &scene_path);
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    result = sandbox3d_project_save_path_state(
        scene_path, &scene_exists, &scene_regular);
    if (result == HENKA_SUCCESS && (!scene_exists || !scene_regular))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    /* Recheck the path boundary and exact target immediately before removal. */
    result = sandbox3d_project_path_validate_no_reparse_ancestors(
        project_root, scene_relative_path);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_save_path_state(
            scene_path, &scene_exists, &scene_regular);
    }
    if (result == HENKA_SUCCESS && (!scene_exists || !scene_regular))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_path_remove_file_if_identity_matches(
            scene_path, expected_identity);
    }

cleanup:
    henka_free(scene_path);
    return result;
}

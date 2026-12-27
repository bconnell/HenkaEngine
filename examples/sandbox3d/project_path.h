#ifndef HENKA_SANDBOX3D_PROJECT_PATH_H
#define HENKA_SANDBOX3D_PROJECT_PATH_H

#include <stdbool.h>
#include <stdint.h>

#include <henka/result.h>

typedef struct sandbox3d_project_file_identity
{
    uint64_t volume_id;
    uint64_t file_id;
} sandbox3d_project_file_identity;

/* Compares bounded UTF-8 project-relative paths using the editor's path
 * identity policy: Windows ignores slash direction and case; other platforms
 * compare the stored path bytes exactly. */
henka_result sandbox3d_project_path_equal(
    const char* left_path,
    const char* right_path,
    bool* out_equal);

/* Determine whether two intended output files have distinct identities.
 * Existing nonregular destinations, hard-link aliases, equal paths and
 * unresolved same-basename directory aliases fail closed. */
henka_result sandbox3d_project_path_validate_distinct_destinations(
    const char* left_path, const char* right_path);

henka_result sandbox3d_project_path_is_reparse_point(
    const char* path,
    bool* out_is_reparse_point);

/* Reads file presence/type and removes files using UTF-8 path semantics. */
henka_result sandbox3d_project_path_get_file_state(
    const char* path,
    bool* out_exists,
    bool* out_regular_file);
henka_result sandbox3d_project_path_get_file_identity(
    const char* path,
    sandbox3d_project_file_identity* out_identity);
/* Removes only the regular file whose identity was captured for confirmation. */
henka_result sandbox3d_project_path_remove_file_if_identity_matches(
    const char* path,
    const sandbox3d_project_file_identity* expected_identity);

/* Checks every existing parent component beneath the project root. The final
 * component is checked by the operation that owns its expected file state. */
henka_result sandbox3d_project_path_validate_no_reparse_ancestors(
    const char* project_root,
    const char* relative_path);
/* Save As may create missing parent directories, but never through an
 * existing symlink/reparse component. Recheck all ancestors after creation. */
henka_result sandbox3d_project_path_prepare_parent_directory(
    const char* project_root,const char* relative_path);

/* Moves a regular file without replacing an existing destination. */
henka_result sandbox3d_project_path_move_no_replace(
    const char* source_path,
    const char* destination_path);

#endif

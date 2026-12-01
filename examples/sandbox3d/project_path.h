#ifndef HENKA_SANDBOX3D_PROJECT_PATH_H
#define HENKA_SANDBOX3D_PROJECT_PATH_H

#include <stdbool.h>

#include <henka/result.h>

/* Compares bounded UTF-8 project-relative paths using the editor's path
 * identity policy: Windows ignores slash direction and case; other platforms
 * compare the stored path bytes exactly. */
henka_result sandbox3d_project_path_equal(
    const char* left_path,
    const char* right_path,
    bool* out_equal);

henka_result sandbox3d_project_path_is_reparse_point(
    const char* path,
    bool* out_is_reparse_point);

/* Checks every existing parent component beneath the project root. The final
 * component is checked by the operation that owns its expected file state. */
henka_result sandbox3d_project_path_validate_no_reparse_ancestors(
    const char* project_root,
    const char* relative_path);

/* Moves a regular file without replacing an existing destination. */
henka_result sandbox3d_project_path_move_no_replace(
    const char* source_path,
    const char* destination_path);

#endif

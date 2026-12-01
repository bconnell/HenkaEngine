#ifndef HENKA_SANDBOX3D_PROJECT_PATH_H
#define HENKA_SANDBOX3D_PROJECT_PATH_H

#include <stdbool.h>

#include <henka/result.h>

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

#ifndef SANDBOX3D_PROJECT_SAVE_TRANSACTION_H
#define SANDBOX3D_PROJECT_SAVE_TRANSACTION_H

#include <stdbool.h>

#include <henka/persistence.h>
#include <henka/scene_document.h>

#include "project_path.h"

/*
 * Stage both project save authorities before publishing either one. If the
 * manifest commit fails after the scene commit, restore the previous scene
 * file (or remove the newly-created scene file).
 */
henka_result sandbox3d_project_save_transaction(
    const henka_scene_document* candidate_scene,
    const henka_settings* candidate_manifest,
    const char* project_root,
    const char* scene_relative_path,
    const char* manifest_relative_path,
    bool allow_scene_replace);

/* Relocates a saved project file and optionally publishes a replacement
 * manifest. The source is restored if manifest publication fails. */
henka_result sandbox3d_project_move_scene_transaction(
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path,
    const char* manifest_relative_path,
    const henka_settings* candidate_manifest);

/* Copies a saved scene file to a new confined project path. The source and
 * project manifest remain unchanged; the destination is published atomically
 * and is never replaced. */
henka_result sandbox3d_project_duplicate_scene_transaction(
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path);

/* Deletes exactly one existing regular scene file under the project root.
 * Callers must establish that the scene is not active or a startup target. */
henka_result sandbox3d_project_delete_scene_transaction(
    const char* project_root,
    const char* scene_relative_path,
    const sandbox3d_project_file_identity* expected_identity);

#endif

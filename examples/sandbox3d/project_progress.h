#ifndef SANDBOX3D_PROJECT_PROGRESS_H
#define SANDBOX3D_PROJECT_PROGRESS_H

#include <henka/result.h>
#include <henka/scene_document.h>
#include <stdbool.h>

typedef struct sandbox3d_project_progress_lock sandbox3d_project_progress_lock;

/* Reject invalid CLI identity/slot before any preference directory creation. */
henka_result sandbox3d_project_progress_validate_options(const char* project_id,const char* slot);
/* Physical directory identity check. A prospective missing root is permitted
 * only when its existing ancestor is outside the authored project. */
henka_result sandbox3d_project_progress_validate_disjoint(const char* project_root,
    const char* preference_root,bool allow_missing);
/* Resolves the actual SDL per-user preference directory, with a noncreating
 * preflight before SDL creates it. Returned UTF-8 path uses henka_free. */
henka_result sandbox3d_project_progress_resolve_user_root(const char* project_root,char** out_root);
/* Locks the exact slot for this process's lifetime. The empty sentinel file
 * is retained, never truncated or unlinked; OS ownership releases on exit. */
henka_result sandbox3d_project_progress_lock_acquire(const char* project_root,
    const char* preference_root,const char* slot,sandbox3d_project_progress_lock** out_lock);
void sandbox3d_project_progress_lock_release(sandbox3d_project_progress_lock* lock);
const char* sandbox3d_project_progress_lock_get_io_root(const sandbox3d_project_progress_lock* lock);
/* Catalog spelling is the canonical identity. Reject ambiguous aliases. */
henka_result sandbox3d_project_progress_canonical_scene(const char* project_root,
    const char* loaded_scene,char out_scene[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES]);

#endif

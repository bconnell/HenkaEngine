#ifndef SANDBOX3D_DOCUMENT_TRANSITION_H
#define SANDBOX3D_DOCUMENT_TRANSITION_H

#include <henka/core.h>

#include "game_authoring.h"
#include "script_editor_model.h"

typedef enum sandbox3d_scene_dirty_state
{
    SANDBOX3D_SCENE_DIRTY_UNKNOWN = 0,
    SANDBOX3D_SCENE_DIRTY_CLEAN,
    SANDBOX3D_SCENE_DIRTY_MODIFIED
} sandbox3d_scene_dirty_state;

typedef struct sandbox3d_close_save_state
{
    sandbox3d_scene_dirty_state scene_dirty;
    henka_result play_stop_result;
    henka_result scene_dirty_query_result;
    bool play_locked;
} sandbox3d_close_save_state;

/* Stops the authoritative Play session, synchronizes the Script Editor lock
 * from Game Authoring, then refreshes scene dirtiness after Play has ended.
 * Unknown dirty state is never projected as clean or modified. */
henka_result sandbox3d_document_transition_prepare_close_save(
    sandbox3d_game_authoring* authoring,
    sandbox3d_script_editor_model* script_editor,
    sandbox3d_close_save_state* out_state);

#endif

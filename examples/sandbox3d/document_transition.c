#include "document_transition.h"

#include <string.h>

henka_result sandbox3d_document_transition_prepare_close_save(
    sandbox3d_game_authoring* authoring,
    sandbox3d_script_editor_model* script_editor,
    sandbox3d_close_save_state* out_state)
{
    bool scene_dirty = true;
    henka_result sync_result = HENKA_SUCCESS;

    if (authoring == NULL || out_state == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    memset(out_state, 0, sizeof(*out_state));
    out_state->scene_dirty = SANDBOX3D_SCENE_DIRTY_UNKNOWN;
    out_state->play_stop_result = HENKA_SUCCESS;
    out_state->scene_dirty_query_result = HENKA_ERROR_INVALID_STATE;

    if (sandbox3d_game_authoring_is_play_locked(authoring))
    {
        out_state->play_stop_result =
            sandbox3d_game_authoring_stop_play(authoring);
    }
    out_state->play_locked =
        sandbox3d_game_authoring_is_play_locked(authoring);
    if (script_editor != NULL)
    {
        sync_result = sandbox3d_script_editor_model_set_play_active(
            script_editor,
            out_state->play_locked);
    }
    if (out_state->play_stop_result != HENKA_SUCCESS)
    {
        return out_state->play_stop_result;
    }
    if (sync_result != HENKA_SUCCESS)
    {
        return sync_result;
    }
    if (out_state->play_locked)
    {
        return HENKA_ERROR_INVALID_STATE;
    }

    out_state->scene_dirty_query_result =
        sandbox3d_game_authoring_has_unsaved_changes(authoring, &scene_dirty);
    if (out_state->scene_dirty_query_result != HENKA_SUCCESS)
    {
        return out_state->scene_dirty_query_result;
    }
    out_state->scene_dirty = scene_dirty
        ? SANDBOX3D_SCENE_DIRTY_MODIFIED
        : SANDBOX3D_SCENE_DIRTY_CLEAN;
    return HENKA_SUCCESS;
}

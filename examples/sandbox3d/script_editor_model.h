#ifndef SANDBOX3D_SCRIPT_EDITOR_MODEL_H
#define SANDBOX3D_SCRIPT_EDITOR_MODEL_H

#include <stdbool.h>
#include <stddef.h>

#include <henka/script_source.h>
#include <henka/henkascript.h>

typedef struct sandbox3d_script_editor_model sandbox3d_script_editor_model;

#define SANDBOX3D_SCRIPT_EDITOR_INDENT_SPACES 4U
#define SANDBOX3D_SCRIPT_EDITOR_MAX_INDENT_SPACES \
    (HENKA_HKS_MAX_TOKENS * SANDBOX3D_SCRIPT_EDITOR_INDENT_SPACES)

/* Produce one newline and the existing bounded indent, including room for
 * the terminator. Shared by the HKS and Lua editor paths. Zero is rejection. */
size_t sandbox3d_script_editor_model_indent_text(
    uint32_t indent_level, char* output, size_t capacity);

henka_result sandbox3d_script_editor_model_create(
    henka_script_language language,
    sandbox3d_script_editor_model** out_model);
void sandbox3d_script_editor_model_destroy(
    sandbox3d_script_editor_model* model);

/* Loads both the working and last-saved bounded documents. The loaded text is
 * clean and the caret/selection are collapsed at the beginning. A replacement
 * is rejected with HENKA_ERROR_INVALID_STATE while different unsaved text is
 * present; identical text is an idempotent no-op. */
henka_result sandbox3d_script_editor_model_load_text(
    sandbox3d_script_editor_model* model,
    const char* source,
    size_t source_size);
henka_result sandbox3d_script_editor_model_load_asset(
    sandbox3d_script_editor_model* model,
    const char* project_root,
    const char* relative_path);
henka_result sandbox3d_script_editor_model_get_source(
    const sandbox3d_script_editor_model* model,
    const char** out_source,
    size_t* out_source_size);
henka_script_language sandbox3d_script_editor_model_get_language(
    const sandbox3d_script_editor_model* model);

/* Returns an original UTF-8 source byte offset and the visible byte length
 * for a line. A CR immediately before LF remains in source but is excluded
 * from the visible span used by layout and drawing. */
bool sandbox3d_script_editor_model_get_line_span(
    const char* source,
    size_t source_size,
    size_t line_index,
    size_t* out_start,
    size_t* out_length);

/* Selection and caret offsets are UTF-8 source byte offsets. Untouched source
 * bytes, including indentation and line endings, remain byte-for-byte intact. */
henka_result sandbox3d_script_editor_model_set_selection(
    sandbox3d_script_editor_model* model,
    size_t anchor_offset,
    size_t caret_offset);
henka_result sandbox3d_script_editor_model_set_caret_offset(
    sandbox3d_script_editor_model* model,
    size_t caret_offset);
henka_result sandbox3d_script_editor_model_set_caret_position(
    sandbox3d_script_editor_model* model,
    size_t line_index,
    size_t column);
henka_result sandbox3d_script_editor_model_replace_selection(
    sandbox3d_script_editor_model* model,
    const char* replacement,
    size_t replacement_size);
/* Editing commands use the current working source and preserve the model's
 * selection transaction. Newline uses the active language lexer; malformed
 * source falls back to a plain newline. Backspace removes a selected range,
 * otherwise one UTF-8 codepoint or an entire CRLF line ending. */
henka_result sandbox3d_script_editor_model_insert_newline(
    sandbox3d_script_editor_model* model);
henka_result sandbox3d_script_editor_model_backspace(
    sandbox3d_script_editor_model* model);
henka_result sandbox3d_script_editor_model_move_vertical(
    sandbox3d_script_editor_model* model,
    int direction);
size_t sandbox3d_script_editor_model_get_caret_offset(
    const sandbox3d_script_editor_model* model);
size_t sandbox3d_script_editor_model_get_caret_line(
    const sandbox3d_script_editor_model* model);
size_t sandbox3d_script_editor_model_get_caret_column(
    const sandbox3d_script_editor_model* model);

henka_result sandbox3d_script_editor_model_set_play_active(
    sandbox3d_script_editor_model* model,
    bool active);
bool sandbox3d_script_editor_model_is_play_active(
    const sandbox3d_script_editor_model* model);
bool sandbox3d_script_editor_model_is_dirty(
    const sandbox3d_script_editor_model* model);
const char* sandbox3d_script_editor_model_get_asset_path(
    const sandbox3d_script_editor_model* model);
henka_result sandbox3d_script_editor_model_set_focused(
    sandbox3d_script_editor_model* model,
    bool focused);
bool sandbox3d_script_editor_model_is_focused(
    const sandbox3d_script_editor_model* model);

henka_result sandbox3d_script_editor_model_validate(
    sandbox3d_script_editor_model* model,
    henka_script_source_diagnostic* out_diagnostic);
henka_result sandbox3d_script_editor_model_revert(
    sandbox3d_script_editor_model* model);
henka_result sandbox3d_script_editor_model_save(
    sandbox3d_script_editor_model* model,
    const char* project_root,
    const char* relative_path);

#endif

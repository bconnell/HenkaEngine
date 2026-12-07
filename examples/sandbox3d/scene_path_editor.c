#include "scene_path_editor.h"
#include "project_path.h"

#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <henka/memory.h>
#include <henka/persistence.h>

static unsigned char sandbox3d_scene_path_editor_normalize_filter_byte(
    char value)
{
    unsigned char byte = (unsigned char)value;
    if (byte == (unsigned char)'\\')
    {
        return (unsigned char)'/';
    }
    if (byte >= (unsigned char)'A' && byte <= (unsigned char)'Z')
    {
        byte = (unsigned char)(byte + ((unsigned char)'a' - (unsigned char)'A'));
    }
    return byte;
}

static size_t sandbox3d_scene_path_editor_bounded_length(
    const char* value,
    size_t capacity)
{
    size_t length = 0U;
    while (length < capacity && value[length] != '\0')
    {
        ++length;
    }
    return length;
}

static bool sandbox3d_scene_path_editor_entry_matches_filter(
    const sandbox3d_scene_path_editor* editor,
    const sandbox3d_project_scene_catalog_entry* entry)
{
    const size_t filter_length = sandbox3d_scene_path_editor_bounded_length(
        editor->relative_path, sizeof(editor->relative_path));
    const size_t path_length = sandbox3d_scene_path_editor_bounded_length(
        entry->relative_path, sizeof(entry->relative_path));
    size_t start;

    if (editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_MOVE ||
        editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE)
    {
        return true;
    }
    if (filter_length == 0U)
    {
        return true;
    }
    if (filter_length > path_length)
    {
        return false;
    }
    for (start = 0U; start <= path_length - filter_length; ++start)
    {
        size_t offset = 0U;
        while (offset < filter_length &&
               sandbox3d_scene_path_editor_normalize_filter_byte(
                   entry->relative_path[start + offset]) ==
               sandbox3d_scene_path_editor_normalize_filter_byte(
                   editor->relative_path[offset]))
        {
            ++offset;
        }
        if (offset == filter_length)
        {
            return true;
        }
    }
    return false;
}

static size_t sandbox3d_scene_path_editor_get_filtered_scene_count(
    const sandbox3d_scene_path_editor* editor)
{
    size_t count = 0U;
    size_t index;
    if (editor == NULL || editor->catalog == NULL)
    {
        return 0U;
    }
    for (index = 0U; index < editor->catalog->count; ++index)
    {
        if (sandbox3d_scene_path_editor_entry_matches_filter(
                editor, &editor->catalog->entries[index]))
        {
            ++count;
        }
    }
    return count;
}

static size_t sandbox3d_scene_path_editor_get_effective_page(
    const sandbox3d_scene_path_editor* editor,
    size_t filtered_scene_count)
{
    const size_t page_count = filtered_scene_count == 0U ? 0U
        : (filtered_scene_count + SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS - 1U) /
            SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS;
    if (page_count == 0U)
    {
        return 0U;
    }
    if (editor->catalog_page >= page_count)
    {
        return page_count - 1U;
    }
    return editor->catalog_page;
}

void sandbox3d_scene_path_editor_reset(
    sandbox3d_scene_path_editor* editor)
{
    if (editor != NULL)
    {
        free(editor->catalog);
        memset(editor, 0, sizeof(*editor));
    }
}

henka_result sandbox3d_scene_path_editor_begin(
    sandbox3d_scene_path_editor* editor,
    sandbox3d_scene_path_editor_mode mode)
{
    if (editor == NULL ||
        (mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_SAVE_AS &&
         mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_OPEN &&
         mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_MOVE &&
         mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (editor->open)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    memset(editor->relative_path, 0, sizeof(editor->relative_path));
    memset(editor->selected_source_relative_path, 0,
        sizeof(editor->selected_source_relative_path));
    memset(editor->selected_catalog_relative_path, 0,
        sizeof(editor->selected_catalog_relative_path));
    memset(editor->delete_confirmation_relative_path, 0,
        sizeof(editor->delete_confirmation_relative_path));
    memset(&editor->delete_confirmation_identity, 0,
        sizeof(editor->delete_confirmation_identity));
    editor->mode = mode;
    editor->catalog_page = 0U;
    editor->catalog_result = mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_SAVE_AS
        ? HENKA_ERROR_PLATFORM : HENKA_SUCCESS;
    editor->catalog_stale = false;
    editor->open = true;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_path_editor_refresh_catalog(
    sandbox3d_scene_path_editor* editor,
    const char* project_root)
{
    sandbox3d_project_scene_catalog* candidate;
    henka_result result;

    if (editor == NULL || !editor->open ||
        (editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_OPEN &&
         editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_MOVE &&
         editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (project_root == NULL || project_root[0] == '\0')
    {
        editor->catalog_result = HENKA_ERROR_INVALID_ARGUMENT;
        editor->catalog_stale = editor->catalog != NULL;
        return editor->catalog_result;
    }
    candidate = (sandbox3d_project_scene_catalog*)malloc(sizeof(*candidate));
    if (candidate == NULL)
    {
        editor->catalog_result = HENKA_ERROR_OUT_OF_MEMORY;
        editor->catalog_stale = editor->catalog != NULL;
        return editor->catalog_result;
    }
    result = sandbox3d_project_scene_catalog_build(project_root, candidate);
    if (result != HENKA_SUCCESS)
    {
        free(candidate);
        editor->catalog_result = result;
        editor->catalog_stale = editor->catalog != NULL;
        return result;
    }
    {
        const bool source_selected =
            (editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_MOVE ||
             editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE) &&
            editor->selected_source_relative_path[0] != '\0';
        const bool catalog_path_selected =
            editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_OPEN &&
            editor->selected_catalog_relative_path[0] != '\0';
        const char* selected_source_match = NULL;
        const char* selected_catalog_match = NULL;
        if (catalog_path_selected)
        {
            size_t index;
            for (index = 0U; index < candidate->count; ++index)
            {
                bool same_path = false;
                result = sandbox3d_project_path_equal(
                    candidate->entries[index].relative_path,
                    editor->selected_catalog_relative_path,
                    &same_path);
                if (result != HENKA_SUCCESS)
                {
                    free(candidate);
                    editor->catalog_result = result;
                    editor->catalog_stale = editor->catalog != NULL;
                    return result;
                }
                if (same_path)
                {
                    selected_catalog_match =
                        candidate->entries[index].relative_path;
                    break;
                }
            }
        }
        if (source_selected)
        {
            size_t index;
            for (index = 0U; index < candidate->count; ++index)
            {
                bool same_path = false;
                result = sandbox3d_project_path_equal(
                    candidate->entries[index].relative_path,
                    editor->selected_source_relative_path,
                    &same_path);
                if (result != HENKA_SUCCESS)
                {
                    free(candidate);
                    editor->catalog_result = result;
                    editor->catalog_stale = editor->catalog != NULL;
                    return result;
                }
                if (same_path)
                {
                    selected_source_match =
                        candidate->entries[index].relative_path;
                    if (strlen(selected_source_match) >=
                        sizeof(editor->selected_source_relative_path))
                    {
                        free(candidate);
                        editor->catalog_result = HENKA_ERROR_LIMIT;
                        editor->catalog_stale = editor->catalog != NULL;
                        return HENKA_ERROR_LIMIT;
                    }
                    break;
                }
            }
        }

        free(editor->catalog);
        editor->catalog = candidate;
        editor->catalog_page = 0U;
        editor->catalog_result = HENKA_SUCCESS;
        editor->catalog_stale = false;
        if (source_selected)
        {
            if (selected_source_match != NULL)
            {
                const size_t source_length = strlen(selected_source_match);
                memcpy(editor->selected_source_relative_path,
                    selected_source_match, source_length + 1U);
            }
            else
            {
                memset(editor->selected_source_relative_path, 0,
                    sizeof(editor->selected_source_relative_path));
            }
        }
        if (catalog_path_selected)
        {
            if (selected_catalog_match != NULL)
            {
                const size_t selected_length =
                    strlen(selected_catalog_match);
                memcpy(editor->selected_catalog_relative_path,
                    selected_catalog_match, selected_length + 1U);
                memcpy(editor->relative_path,
                    selected_catalog_match, selected_length + 1U);
            }
            else
            {
                memset(editor->selected_catalog_relative_path, 0,
                    sizeof(editor->selected_catalog_relative_path));
                memset(editor->relative_path, 0,
                    sizeof(editor->relative_path));
                sandbox3d_scene_path_editor_cancel_delete_confirmation(
                    editor);
            }
        }
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_path_editor_select_source(
    sandbox3d_scene_path_editor* editor,
    const char* source_relative_path)
{
    size_t source_length;
    size_t index;
    henka_result result;

    if (editor == NULL || !editor->open ||
        (editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_MOVE &&
         editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE) ||
        editor->catalog == NULL || editor->catalog_stale ||
        editor->catalog_result != HENKA_SUCCESS ||
        source_relative_path == NULL || source_relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_length = strlen(source_relative_path);
    if (source_length >= sizeof(editor->selected_source_relative_path))
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < editor->catalog->count; ++index)
    {
        bool same_path = false;
        result = sandbox3d_project_path_equal(
            editor->catalog->entries[index].relative_path,
            source_relative_path,
            &same_path);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        if (same_path)
        {
            const char* const catalog_path =
                editor->catalog->entries[index].relative_path;
            const size_t catalog_path_length = strlen(catalog_path);
            char destination_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
            size_t destination_length = catalog_path_length;
            const char* destination_source = catalog_path;
            if (catalog_path_length >=
                sizeof(editor->selected_source_relative_path))
            {
                return HENKA_ERROR_LIMIT;
            }
            if (editor->mode ==
                SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE)
            {
                static const char duplicate_suffix[] = "_copy.hscene";
                const size_t extension_length = sizeof(".hscene") - 1U;
                const size_t suffix_length = sizeof(duplicate_suffix) - 1U;
                size_t stem_length;
                if (catalog_path_length < extension_length)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                stem_length = catalog_path_length - extension_length;
                if (stem_length + suffix_length >= sizeof(destination_path))
                {
                    return HENKA_ERROR_LIMIT;
                }
                memcpy(destination_path, catalog_path, stem_length);
                memcpy(destination_path + stem_length, duplicate_suffix,
                    suffix_length + 1U);
                destination_source = destination_path;
                destination_length = stem_length + suffix_length;
            }
            memcpy(editor->selected_source_relative_path,
                catalog_path, catalog_path_length + 1U);
            memcpy(editor->relative_path,
                destination_source, destination_length + 1U);
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result sandbox3d_scene_path_editor_begin_delete_confirmation(
    sandbox3d_scene_path_editor* editor,
    const char* project_root)
{
    char* absolute_path = NULL;
    sandbox3d_project_file_identity identity = {0U, 0U};
    bool selected_path_matches = false;
    henka_result result;
    size_t path_length;

    if (editor == NULL || !editor->open ||
        editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_OPEN ||
        editor->selected_catalog_relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    result = sandbox3d_scene_path_editor_refresh_catalog(editor, project_root);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (editor->selected_catalog_relative_path[0] == '\0' ||
        editor->catalog == NULL || editor->catalog_stale ||
        editor->catalog_result != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    result = sandbox3d_project_path_equal(
        editor->relative_path,
        editor->selected_catalog_relative_path,
        &selected_path_matches);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (!selected_path_matches)
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    result = sandbox3d_project_path_validate_no_reparse_ancestors(
        project_root, editor->selected_catalog_relative_path);
    if (result == HENKA_SUCCESS)
    {
        result = henka_path_resolve_confined(
            project_root,
            editor->selected_catalog_relative_path,
            &absolute_path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_path_get_file_identity(
            absolute_path, &identity);
    }
    henka_free(absolute_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    path_length = strlen(editor->selected_catalog_relative_path);
    if (path_length >= sizeof(editor->delete_confirmation_relative_path))
    {
        return HENKA_ERROR_LIMIT;
    }
    memcpy(editor->delete_confirmation_relative_path,
        editor->selected_catalog_relative_path, path_length + 1U);
    editor->delete_confirmation_identity = identity;
    editor->delete_confirmation_active = true;
    return HENKA_SUCCESS;
}

void sandbox3d_scene_path_editor_cancel_delete_confirmation(
    sandbox3d_scene_path_editor* editor)
{
    if (editor != NULL)
    {
        editor->delete_confirmation_active = false;
        memset(editor->delete_confirmation_relative_path, 0,
            sizeof(editor->delete_confirmation_relative_path));
        memset(&editor->delete_confirmation_identity, 0,
            sizeof(editor->delete_confirmation_identity));
    }
}

henka_result sandbox3d_scene_path_editor_finish_delete_confirmation(
    sandbox3d_scene_path_editor* editor,
    const char* project_root)
{
    if (editor == NULL || !editor->open ||
        editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_OPEN ||
        !editor->delete_confirmation_active)
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    sandbox3d_scene_path_editor_cancel_delete_confirmation(editor);
    memset(editor->selected_catalog_relative_path, 0,
        sizeof(editor->selected_catalog_relative_path));
    memset(editor->relative_path, 0, sizeof(editor->relative_path));
    return sandbox3d_scene_path_editor_refresh_catalog(editor, project_root);
}

static size_t sandbox3d_scene_path_editor_utf8_sequence_length(
    unsigned char lead)
{
    if (lead < 0x80U)
    {
        return 1U;
    }
    if ((lead & 0xE0U) == 0xC0U)
    {
        return 2U;
    }
    if ((lead & 0xF0U) == 0xE0U)
    {
        return 3U;
    }
    if ((lead & 0xF8U) == 0xF0U)
    {
        return 4U;
    }
    return 1U;
}

static henka_result sandbox3d_scene_path_editor_wrap_confirmation_path(
    const henka_ui_context* ui,
    const char* path,
    int maximum_width,
    size_t* out_starts,
    size_t* out_lengths,
    size_t line_capacity,
    size_t* out_line_count)
{
    const size_t path_length = strlen(path);
    size_t offset = 0U;
    size_t line_count = 0U;

    if (ui == NULL || path == NULL || path_length == 0U ||
        out_starts == NULL || out_lengths == NULL || out_line_count == NULL ||
        maximum_width <= 0)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    while (offset < path_length)
    {
        const size_t line_start = offset;
        size_t cursor = offset;
        size_t line_end = offset;
        while (cursor < path_length)
        {
            size_t sequence_length =
                sandbox3d_scene_path_editor_utf8_sequence_length(
                    (unsigned char)path[cursor]);
            size_t candidate_length;
            int measured_width = 0;
            int measured_height = 0;
            char candidate[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
            henka_result result;

            if (sequence_length > path_length - cursor)
            {
                sequence_length = 1U;
            }
            candidate_length = cursor + sequence_length - line_start;
            if (candidate_length >= sizeof(candidate))
            {
                return HENKA_ERROR_LIMIT;
            }
            memcpy(candidate, path + line_start, candidate_length);
            candidate[candidate_length] = '\0';
            result = henka_ui_measure_text_for_context(
                ui, candidate, 1.0f, &measured_width, &measured_height);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
            if (measured_width > maximum_width)
            {
                break;
            }
            cursor += sequence_length;
            line_end = cursor;
        }
        if (line_end == line_start || line_count >= line_capacity)
        {
            return HENKA_ERROR_LIMIT;
        }
        out_starts[line_count] = line_start;
        out_lengths[line_count] = line_end - line_start;
        ++line_count;
        offset = line_end;
    }
    *out_line_count = line_count;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_path_editor_draw_delete_confirmation(
    sandbox3d_scene_path_editor* editor,
    henka_ui_context* ui,
    int content_width,
    int content_height,
    sandbox3d_scene_path_editor_delete_confirmation_layout* out_layout,
    sandbox3d_scene_path_editor_action* out_action)
{
    const float padding = 20.0f;
    const float gap = 8.0f;
    const float button_height = 40.0f;
    const float available_width = (float)content_width - 32.0f;
    const float maximum_height = (float)content_height - 32.0f;
    const float width = fminf(720.0f, available_width);
    const float left = ((float)content_width - width) * 0.5f;
    const int text_width = (int)(width - padding * 2.0f);
    size_t line_starts[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    size_t line_lengths[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    size_t line_count = 0U;
    int font_width = 0;
    int font_height = 0;
    float line_height;
    float path_top = 126.0f;
    float required_height;
    float top;
    float button_y;
    float button_width;
    bool path_fits = false;
    henka_result wrap_result;
    size_t line;

    if (out_action != NULL)
    {
        *out_action = SANDBOX3D_SCENE_PATH_EDITOR_ACTION_NONE;
    }
    if (out_layout != NULL)
    {
        memset(out_layout, 0, sizeof(*out_layout));
    }
    if (editor == NULL || !editor->open ||
        editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_OPEN ||
        !editor->delete_confirmation_active ||
        editor->delete_confirmation_relative_path[0] == '\0' ||
        ui == NULL || out_layout == NULL || out_action == NULL ||
        content_width <= 0 || content_height <= 0)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    wrap_result = henka_ui_measure_text_for_context(
        ui, "Hg", 1.0f, &font_width, &font_height);
    if (wrap_result == HENKA_SUCCESS)
    {
        wrap_result = sandbox3d_scene_path_editor_wrap_confirmation_path(
            ui,
            editor->delete_confirmation_relative_path,
            text_width,
            line_starts,
            line_lengths,
            sizeof(line_starts) / sizeof(line_starts[0]),
            &line_count);
    }
    line_height = fmaxf(20.0f, (float)font_height + 6.0f);
    required_height = path_top + (float)line_count * line_height + 72.0f;
    path_fits = wrap_result == HENKA_SUCCESS && width >= 280.0f &&
        required_height <= maximum_height;

    if (!path_fits)
    {
        const float compact_height = fminf(220.0f, maximum_height);
        henka_ui_rect panel;
        if (width < 220.0f || compact_height < 130.0f)
        {
            return HENKA_ERROR_LIMIT;
        }
        top = ((float)content_height - compact_height) * 0.5f;
        panel = (henka_ui_rect){left, top, width, compact_height};
        out_layout->panel = panel;
        out_layout->cancel_button = (henka_ui_rect){
            left + (width - fminf(220.0f, width - padding * 2.0f)) * 0.5f,
            top + compact_height - padding - button_height,
            fminf(220.0f, width - padding * 2.0f),
            button_height};
        wrap_result = henka_ui_overlay_rect(
            ui,
            (henka_ui_rect){0.0f, 0.0f,
                (float)content_width, (float)content_height},
            (henka_vec4){0.0f, 0.0f, 0.0f, 0.62f});
        if (wrap_result != HENKA_SUCCESS)
        {
            return wrap_result;
        }
        wrap_result = henka_ui_panel(ui, panel, "Delete Scene");
        if (wrap_result != HENKA_SUCCESS)
        {
            return wrap_result;
        }
        wrap_result = henka_ui_label(
            ui, left + padding, top + 62.0f, 1.0f,
            "The full path does not fit at this size.");
        if (wrap_result == HENKA_SUCCESS)
        {
            wrap_result = henka_ui_label(
                ui, left + padding, top + 86.0f, 1.0f,
                "Resize the editor to review the scene path.");
        }
        if (wrap_result != HENKA_SUCCESS)
        {
            return wrap_result;
        }
        out_layout->confirm_available = false;
        if (henka_ui_button(
                ui, "game_authoring_delete_scene_keep",
                out_layout->cancel_button, "Keep Scene"))
        {
            *out_action =
                SANDBOX3D_SCENE_PATH_EDITOR_ACTION_CANCEL_DELETE;
        }
        return HENKA_SUCCESS;
    }

    top = ((float)content_height - required_height) * 0.5f;
    out_layout->panel = (henka_ui_rect){left, top, width, required_height};
    button_y = top + required_height - padding - button_height;
    button_width = (width - padding * 2.0f - gap) * 0.5f;
    out_layout->confirm_button = (henka_ui_rect){
        left + padding, button_y, button_width, button_height};
    out_layout->cancel_button = (henka_ui_rect){
        left + padding + button_width + gap,
        button_y, button_width, button_height};
    out_layout->path_line_count = line_count;
    out_layout->confirm_available = true;

    wrap_result = henka_ui_overlay_rect(
        ui,
        (henka_ui_rect){0.0f, 0.0f,
            (float)content_width, (float)content_height},
        (henka_vec4){0.0f, 0.0f, 0.0f, 0.62f});
    if (wrap_result != HENKA_SUCCESS)
    {
        return wrap_result;
    }
    wrap_result = henka_ui_panel(
        ui, out_layout->panel, "Delete Scene");
    if (wrap_result != HENKA_SUCCESS)
    {
        return wrap_result;
    }
    wrap_result = henka_ui_label(
        ui, left + padding, top + 56.0f, 1.0f,
        "Permanently delete this project scene?");
    if (wrap_result == HENKA_SUCCESS)
    {
        wrap_result = henka_ui_label(
            ui, left + padding, top + 78.0f, 1.0f,
            "This action cannot be undone.");
    }
    if (wrap_result == HENKA_SUCCESS)
    {
        wrap_result = henka_ui_label(
            ui, left + padding, top + 102.0f, 1.0f,
            "Selected scene path:");
    }
    if (wrap_result != HENKA_SUCCESS)
    {
        return wrap_result;
    }
    for (line = 0U; line < line_count; ++line)
    {
        char line_text[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        memcpy(line_text,
            editor->delete_confirmation_relative_path + line_starts[line],
            line_lengths[line]);
        line_text[line_lengths[line]] = '\0';
        wrap_result = henka_ui_label(
            ui,
            left + padding,
            top + path_top + (float)line * line_height,
            1.0f,
            line_text);
        if (wrap_result != HENKA_SUCCESS)
        {
            return wrap_result;
        }
    }
    if (henka_ui_button(
            ui, "game_authoring_delete_scene_confirm",
            out_layout->confirm_button, "Delete Scene"))
    {
        *out_action =
            SANDBOX3D_SCENE_PATH_EDITOR_ACTION_CONFIRM_DELETE;
    }
    else if (henka_ui_button(
                 ui, "game_authoring_delete_scene_keep",
                 out_layout->cancel_button, "Keep Scene"))
    {
        *out_action =
            SANDBOX3D_SCENE_PATH_EDITOR_ACTION_CANCEL_DELETE;
    }
    return HENKA_SUCCESS;
}

void sandbox3d_scene_path_editor_get_catalog_state(
    const sandbox3d_scene_path_editor* editor,
    size_t* out_scene_count,
    size_t* out_page,
    size_t* out_page_count,
    henka_result* out_refresh_result,
    bool* out_stale)
{
    const size_t scene_count =
        sandbox3d_scene_path_editor_get_filtered_scene_count(editor);
    const size_t page_count = scene_count == 0U ? 0U
        : (scene_count + SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS - 1U) /
            SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS;

    if (out_scene_count != NULL)
    {
        *out_scene_count = scene_count;
    }
    if (out_page != NULL)
    {
        *out_page = sandbox3d_scene_path_editor_get_effective_page(
            editor, scene_count);
    }
    if (out_page_count != NULL)
    {
        *out_page_count = page_count;
    }
    if (out_refresh_result != NULL)
    {
        *out_refresh_result = editor != NULL
            ? editor->catalog_result : HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (out_stale != NULL)
    {
        *out_stale = editor != NULL && editor->catalog_stale;
    }
}

henka_result sandbox3d_scene_path_editor_get_visible_catalog_entry(
    const sandbox3d_scene_path_editor* editor,
    size_t visible_row,
    const char** out_relative_path)
{
    size_t filtered_scene_count;
    size_t page;
    size_t target_index;
    size_t filtered_index = 0U;
    size_t catalog_index;
    if (out_relative_path != NULL)
    {
        *out_relative_path = NULL;
    }
    if (editor == NULL || out_relative_path == NULL ||
        visible_row >= SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (editor->catalog == NULL)
    {
        return HENKA_ERROR_LIMIT;
    }
    filtered_scene_count =
        sandbox3d_scene_path_editor_get_filtered_scene_count(editor);
    page = sandbox3d_scene_path_editor_get_effective_page(
        editor, filtered_scene_count);
    if (page > (SIZE_MAX - visible_row) /
            SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS)
    {
        return HENKA_ERROR_LIMIT;
    }
    target_index = page * SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS +
        visible_row;
    for (catalog_index = 0U;
         catalog_index < editor->catalog->count;
         ++catalog_index)
    {
        const sandbox3d_project_scene_catalog_entry* entry =
            &editor->catalog->entries[catalog_index];
        if (!sandbox3d_scene_path_editor_entry_matches_filter(editor, entry))
        {
            continue;
        }
        if (filtered_index == target_index)
        {
            *out_relative_path = entry->relative_path;
            return HENKA_SUCCESS;
        }
        ++filtered_index;
    }
    return HENKA_ERROR_LIMIT;
}

static bool sandbox3d_scene_path_editor_selected_catalog_entry_is_visible(
    const sandbox3d_scene_path_editor* editor)
{
    size_t row;
    if (editor == NULL ||
        editor->selected_catalog_relative_path[0] == '\0')
    {
        return false;
    }
    for (row = 0U;
         row < SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS;
         ++row)
    {
        const char* visible_path = NULL;
        if (sandbox3d_scene_path_editor_get_visible_catalog_entry(
                editor, row, &visible_path) == HENKA_SUCCESS &&
            visible_path != NULL &&
            strcmp(visible_path,
                editor->selected_catalog_relative_path) == 0)
        {
            return true;
        }
    }
    return false;
}

henka_result sandbox3d_scene_path_editor_get_catalog_signature(
    const sandbox3d_scene_path_editor* editor,
    char* out_signature,
    size_t signature_capacity)
{
    size_t scene_count = 0U;
    size_t page = 0U;
    size_t page_count = 0U;
    henka_result refresh_result = HENKA_ERROR_INVALID_ARGUMENT;
    bool stale = false;
    size_t signature_length;
    size_t row;
    int written;

    if (editor == NULL || out_signature == NULL || signature_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    out_signature[0] = '\0';
    sandbox3d_scene_path_editor_get_catalog_state(
        editor,
        &scene_count,
        &page,
        &page_count,
        &refresh_result,
        &stale);
    written = snprintf(
        out_signature,
        signature_capacity,
        "%d:%zu:%zu:%zu:%d:%u:%s:%s",
        (int)editor->mode,
        scene_count,
        page,
        page_count,
        (int)refresh_result,
        stale ? 1U : 0U,
        editor->relative_path,
        editor->selected_source_relative_path);
    if (written < 0 || (size_t)written >= signature_capacity)
    {
        out_signature[0] = '\0';
        return HENKA_ERROR_LIMIT;
    }
    signature_length = (size_t)written;
    for (row = 0U;
         row < SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS;
         ++row)
    {
        const char* relative_path = NULL;
        const char* signature_path =
            sandbox3d_scene_path_editor_get_visible_catalog_entry(
                editor, row, &relative_path) == HENKA_SUCCESS
            ? relative_path : "-";
        const size_t remaining = signature_capacity - signature_length;
        written = snprintf(
            out_signature + signature_length,
            remaining,
            ":%s",
            signature_path);
        if (written < 0 || (size_t)written >= remaining)
        {
            out_signature[0] = '\0';
            return HENKA_ERROR_LIMIT;
        }
        signature_length += (size_t)written;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_path_editor_format_catalog_status(
    const sandbox3d_scene_path_editor* editor,
    char* out_status,
    size_t status_capacity)
{
    const char* status = NULL;
    size_t scene_count = 0U;
    size_t source_length;
    size_t destination_length;
    henka_result refresh_result = HENKA_SUCCESS;
    bool stale = false;
    int written;

    if (editor == NULL || out_status == NULL || status_capacity == 0U ||
        (editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_OPEN &&
         editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_MOVE &&
         editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    out_status[0] = '\0';
    sandbox3d_scene_path_editor_get_catalog_state(
        editor, &scene_count, NULL, NULL, &refresh_result, &stale);

    if (refresh_result != HENKA_SUCCESS)
    {
        status = stale
            ? "Refresh failed; stale list."
            : "Scene list unavailable.";
    }
    else if (editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_MOVE ||
             editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE)
    {
        const bool duplicating_scene = editor->mode ==
            SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE;
        source_length = sandbox3d_scene_path_editor_bounded_length(
            editor->selected_source_relative_path,
            sizeof(editor->selected_source_relative_path));
        destination_length = sandbox3d_scene_path_editor_bounded_length(
            editor->relative_path, sizeof(editor->relative_path));

        if (source_length == 0U)
        {
            status = duplicating_scene
                ? "Select a source scene to copy."
                : "Select a source scene to move.";
        }
        else if (source_length >=
                     sizeof(editor->selected_source_relative_path) ||
                 destination_length >= sizeof(editor->relative_path))
        {
            status = "Destination path could not be compared.";
        }
        else if (destination_length == 0U)
        {
            status = "Source selected; enter destination.";
        }
        else
        {
            bool same_path = false;
            const henka_result compare_result = sandbox3d_project_path_equal(
                editor->selected_source_relative_path,
                editor->relative_path,
                &same_path);
            if (compare_result != HENKA_SUCCESS)
            {
                status = "Destination path could not be compared.";
            }
            else if (same_path)
            {
                status = "Choose a different project-relative .hscene destination.";
            }
            else
            {
                status = duplicating_scene
                    ? "Destination ready; choose Copy."
                    : "Destination ready; choose Move.";
            }
        }
    }
    else if (scene_count == 0U && editor->relative_path[0] != '\0')
    {
        status = "No matching scenes.";
    }
    else if (scene_count == 0U)
    {
        status = "No scenes found.";
    }
    else if (editor->relative_path[0] != '\0')
    {
        written = snprintf(out_status, status_capacity, "%zu matches", scene_count);
        if (written < 0 || (size_t)written >= status_capacity)
        {
            out_status[0] = '\0';
            return HENKA_ERROR_LIMIT;
        }
        return HENKA_SUCCESS;
    }
    else
    {
        written = snprintf(out_status, status_capacity, "%zu scenes", scene_count);
        if (written < 0 || (size_t)written >= status_capacity)
        {
            out_status[0] = '\0';
            return HENKA_ERROR_LIMIT;
        }
        return HENKA_SUCCESS;
    }

    written = snprintf(out_status, status_capacity, "%s", status);
    if (written < 0 || (size_t)written >= status_capacity)
    {
        out_status[0] = '\0';
        return HENKA_ERROR_LIMIT;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_path_editor_draw(
    sandbox3d_scene_path_editor* editor,
    henka_ui_context* ui,
    const char* project_root,
    const sandbox3d_editor_details_scene_actions_layout* layout,
    sandbox3d_scene_path_editor_action* out_action)
{
    bool text_changed = false;
    const bool opening_scene = editor != NULL &&
        editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_OPEN;
    const bool moving_scene = editor != NULL &&
        editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_MOVE;
    const bool duplicating_scene = editor != NULL &&
        editor->mode == SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE;
    const bool selecting_source = moving_scene || duplicating_scene;
    const bool showing_scene_catalog = opening_scene || selecting_source;
    henka_result result;

    if (out_action != NULL)
    {
        *out_action = SANDBOX3D_SCENE_PATH_EDITOR_ACTION_NONE;
    }
    if (editor == NULL || !editor->open || ui == NULL || layout == NULL ||
        out_action == NULL || !layout->visible || !layout->path_editor_open ||
        !layout->path_editor_available ||
        (editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_SAVE_AS &&
         editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_OPEN &&
         editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_MOVE &&
         editor->mode != SANDBOX3D_SCENE_PATH_EDITOR_MODE_DUPLICATE))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_ui_label(
        ui,
        layout->path_label.x + 3.0f,
        layout->path_label.y + 5.0f,
        1.0f,
        selecting_source ? "To" : "Path");
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_ui_text_field(
        ui,
        opening_scene
            ? "game_authoring_open_scene_relative_path"
            : (moving_scene
                ? "game_authoring_move_scene_destination_path"
                : (duplicating_scene
                    ? "game_authoring_duplicate_scene_destination_path"
                    : "game_authoring_save_as_relative_path")),
        layout->path_field,
        editor->relative_path,
        sizeof(editor->relative_path),
        &text_changed);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (text_changed && opening_scene)
    {
        memset(editor->selected_catalog_relative_path, 0,
            sizeof(editor->selected_catalog_relative_path));
        sandbox3d_scene_path_editor_cancel_delete_confirmation(editor);
    }
    if (text_changed && !selecting_source)
    {
        editor->catalog_page = 0U;
    }

    if (showing_scene_catalog)
    {
        size_t scene_count = 0U;
        size_t page = 0U;
        size_t page_count = 0U;
        size_t row;
        char status[64];

        if ((opening_scene && !layout->path_editor_open_scene) ||
            (moving_scene && !layout->path_editor_move_scene) ||
            (duplicating_scene &&
             !layout->path_editor_duplicate_scene) ||
            (layout->path_catalog_visible_entry_count != 0U &&
             layout->path_catalog_visible_entry_count !=
                SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (layout->path_catalog_visible_entry_count == 0U)
        {
            result = henka_ui_label(
                ui,
                layout->path_catalog_status_label.x + 2.0f,
                layout->path_catalog_status_label.y + 4.0f,
                1.0f,
                "Taller panel shows scenes.");
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
        }
        else
        {
            if (henka_ui_button(
                    ui,
                    opening_scene
                        ? "game_authoring_open_scene_catalog_refresh"
                        : (moving_scene
                            ? "game_authoring_move_scene_catalog_refresh"
                            : "game_authoring_duplicate_scene_catalog_refresh"),
                    layout->path_refresh_catalog_button,
                    "Refresh"))
            {
                (void)sandbox3d_scene_path_editor_refresh_catalog(
                    editor, project_root);
            }
            sandbox3d_scene_path_editor_get_catalog_state(
                editor, &scene_count, &page, &page_count, NULL, NULL);
            editor->catalog_page = page;
            result = sandbox3d_scene_path_editor_format_catalog_status(
                editor, status, sizeof(status));
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
            result = henka_ui_label(
                ui,
                layout->path_catalog_status_label.x + 2.0f,
                layout->path_catalog_status_label.y + 4.0f,
                1.0f,
                status);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
            for (row = 0U;
                 row < SANDBOX3D_EDITOR_SCENE_CATALOG_VISIBLE_ROWS;
                 ++row)
            {
                const char* selected_path = NULL;
                char row_label[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES + 24U];
                if (sandbox3d_scene_path_editor_get_visible_catalog_entry(
                        editor, row, &selected_path) != HENKA_SUCCESS)
                {
                    continue;
                }
                if (selecting_source &&
                    strcmp(selected_path,
                        editor->selected_source_relative_path) == 0)
                {
                    (void)snprintf(row_label, sizeof(row_label),
                        duplicating_scene ? "[Copy source] %s" : "[Source] %s",
                        selected_path);
                }
                else if (opening_scene &&
                         strcmp(selected_path,
                             editor->selected_catalog_relative_path) == 0)
                {
                    (void)snprintf(row_label, sizeof(row_label),
                        "[Selected] %s", selected_path);
                }
                else
                {
                    (void)snprintf(row_label, sizeof(row_label), "%s",
                        selected_path);
                }
                if (henka_ui_button(
                        ui,
                        moving_scene
                            ? (row == 0U
                                ? "game_authoring_move_scene_catalog_entry_0"
                                : (row == 1U
                                    ? "game_authoring_move_scene_catalog_entry_1"
                                    : "game_authoring_move_scene_catalog_entry_2"))
                            : (duplicating_scene
                                ? (row == 0U
                                    ? "game_authoring_duplicate_scene_catalog_entry_0"
                                    : (row == 1U
                                        ? "game_authoring_duplicate_scene_catalog_entry_1"
                                        : "game_authoring_duplicate_scene_catalog_entry_2"))
                                : (row == 0U
                                    ? "game_authoring_open_scene_catalog_entry_0"
                                    : (row == 1U
                                        ? "game_authoring_open_scene_catalog_entry_1"
                                        : "game_authoring_open_scene_catalog_entry_2"))),
                        layout->path_catalog_entry_buttons[row],
                        row_label))
                {
                    if (selecting_source)
                    {
                        result = sandbox3d_scene_path_editor_select_source(
                            editor, selected_path);
                        if (result != HENKA_SUCCESS)
                        {
                            return result;
                        }
                    }
                    else
                    {
                        const size_t selected_path_length =
                            strlen(selected_path);
                        memcpy(editor->relative_path, selected_path,
                            selected_path_length + 1U);
                        if (opening_scene)
                        {
                            memcpy(editor->selected_catalog_relative_path,
                                selected_path, selected_path_length + 1U);
                            sandbox3d_scene_path_editor_cancel_delete_confirmation(
                                editor);
                        }
                    }
                }
            }
            if (page_count > 1U)
            {
                char page_label[32];
                const char* const previous_button_id = opening_scene
                    ? "game_authoring_open_scene_catalog_previous"
                    : (moving_scene
                        ? "game_authoring_move_scene_catalog_previous"
                        : "game_authoring_duplicate_scene_catalog_previous");
                const char* const next_button_id = opening_scene
                    ? "game_authoring_open_scene_catalog_next"
                    : (moving_scene
                        ? "game_authoring_move_scene_catalog_next"
                        : "game_authoring_duplicate_scene_catalog_next");
                if (henka_ui_button(
                        ui,
                        previous_button_id,
                        layout->path_catalog_previous_button,
                        "Prev") && editor->catalog_page > 0U)
                {
                    --editor->catalog_page;
                }
                if (henka_ui_button(
                        ui,
                        next_button_id,
                        layout->path_catalog_next_button,
                        "Next") && editor->catalog_page + 1U < page_count)
                {
                    ++editor->catalog_page;
                }
                (void)snprintf(page_label, sizeof(page_label), "%zu/%zu",
                    editor->catalog_page + 1U, page_count);
                result = henka_ui_label(
                    ui,
                    layout->path_catalog_page_label.x + 2.0f,
                    layout->path_catalog_page_label.y + 4.0f,
                    1.0f,
                    page_label);
                if (result != HENKA_SUCCESS)
                {
                    return result;
                }
            }
            else if (page_count == 1U)
            {
                result = henka_ui_label(
                    ui,
                    layout->path_catalog_page_label.x + 2.0f,
                    layout->path_catalog_page_label.y + 4.0f,
                    1.0f,
                    "1/1");
                if (result != HENKA_SUCCESS)
                {
                    return result;
                }
            }
        }
    }

    if (opening_scene && layout->path_catalog_visible_entry_count > 0U)
    {
        if (sandbox3d_scene_path_editor_selected_catalog_entry_is_visible(
                editor))
        {
            if (henka_ui_button(
                    ui,
                    "game_authoring_open_scene_delete",
                    layout->path_delete_button,
                    "Delete"))
            {
                *out_action =
                    SANDBOX3D_SCENE_PATH_EDITOR_ACTION_REQUEST_DELETE;
                return HENKA_SUCCESS;
            }
        }
        else
        {
            result = henka_ui_label(
                ui,
                layout->path_delete_button.x + 2.0f,
                layout->path_delete_button.y + 4.0f,
                1.0f,
                "Select");
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
        }
    }

    if (opening_scene && henka_ui_button(
            ui,
            "game_authoring_open_scene_set_startup",
            layout->path_set_startup_button,
            "Startup"))
    {
        *out_action = SANDBOX3D_SCENE_PATH_EDITOR_ACTION_SET_STARTUP;
        return HENKA_SUCCESS;
    }

    if (henka_ui_button(
            ui,
            opening_scene
                ? "game_authoring_open_scene_confirm"
                : (moving_scene
                    ? "game_authoring_move_scene_confirm"
                    : (duplicating_scene
                        ? "game_authoring_duplicate_scene_confirm"
                        : "game_authoring_save_as_confirm")),
            layout->path_confirm_button,
            opening_scene ? "Open" : (moving_scene ? "Move" :
                (duplicating_scene ? "Copy" : "Save"))))
    {
        *out_action = opening_scene
            ? SANDBOX3D_SCENE_PATH_EDITOR_ACTION_OPEN
            : (moving_scene
                ? SANDBOX3D_SCENE_PATH_EDITOR_ACTION_MOVE
                : (duplicating_scene
                    ? SANDBOX3D_SCENE_PATH_EDITOR_ACTION_DUPLICATE
                    : SANDBOX3D_SCENE_PATH_EDITOR_ACTION_SAVE));
    }
    else if (henka_ui_button(
                 ui,
                 opening_scene
                    ? "game_authoring_open_scene_cancel"
                    : (moving_scene
                        ? "game_authoring_move_scene_cancel"
                        : (duplicating_scene
                            ? "game_authoring_duplicate_scene_cancel"
                            : "game_authoring_save_as_cancel")),
                 layout->path_cancel_button,
                 "Cancel"))
    {
        *out_action = SANDBOX3D_SCENE_PATH_EDITOR_ACTION_CANCEL;
    }
    return HENKA_SUCCESS;
}

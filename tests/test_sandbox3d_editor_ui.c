#include "test_suite.h"

#include <float.h>
#include <math.h>
#include <string.h>

#include <henka/persistence.h>

#include "../examples/sandbox3d/editor_ui_state.h"
#include "../examples/sandbox3d/editor_scale_control.h"
#include "../examples/sandbox3d/editor_utility_settings_layout.h"
#include "../examples/sandbox3d/modeling_toolbar.h"

void henka_test_sandbox3d_editor_ui(void)
{
    sandbox3d_modeling_toolbar_state toolbar;
    char toolbar_summary[96];
    char toolbar_options_summary[96];
    henka_settings* settings;
    sandbox3d_editor_ui_state invalid_state;
    sandbox3d_editor_ui_state legacy_state;
    sandbox3d_editor_ui_state state;
    sandbox3d_editor_ui_state stored;

    settings = NULL;
    HENKA_TEST_ASSERT(
        henka_settings_create(&settings) == HENKA_SUCCESS);

    sandbox3d_modeling_toolbar_state_reset(&toolbar);
    HENKA_TEST_ASSERT(
        toolbar.selection_mode == SANDBOX3D_AUTHORING_SELECTION_FACE);
    HENKA_TEST_ASSERT(
        toolbar.transform_tool == SANDBOX3D_TRANSFORM_TOOL_NONE);
    HENKA_TEST_ASSERT(
        toolbar.orientation_mode == SANDBOX3D_AUTHORING_ORIENTATION_WORLD);
    HENKA_TEST_ASSERT(
        toolbar.pivot_mode == SANDBOX3D_AUTHORING_PIVOT_MEDIAN);
    HENKA_TEST_ASSERT(!toolbar.snap_enabled);
    HENKA_TEST_ASSERT(!toolbar.xray_enabled);
    HENKA_TEST_ASSERT(!toolbar.options_expanded);
    HENKA_TEST_ASSERT(!toolbar.authoring_available);
    HENKA_TEST_ASSERT(
        strcmp(
            sandbox3d_modeling_toolbar_selection_label(
                SANDBOX3D_AUTHORING_SELECTION_VERTEX),
            "Vertex") == 0);
    HENKA_TEST_ASSERT(
        strcmp(
            sandbox3d_modeling_toolbar_disabled_reason(
                SANDBOX3D_MODELING_TOOLBAR_ACTION_MOVE,
                &toolbar),
            "Make the selected asset editable first.") == 0);
    HENKA_TEST_ASSERT(
        strcmp(
            sandbox3d_modeling_toolbar_disabled_reason(
                SANDBOX3D_MODELING_TOOLBAR_ACTION_XRAY,
                &toolbar),
            "Make the selected asset editable first.") == 0);
    toolbar.authoring_available = true;
    HENKA_TEST_ASSERT(
        strcmp(
            sandbox3d_modeling_toolbar_action_tooltip(
                SANDBOX3D_MODELING_TOOLBAR_ACTION_XRAY),
            "Select front-facing components through occluding mesh surfaces.") == 0);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_toolbar_format_summary(
            &toolbar,
            toolbar_summary,
            sizeof(toolbar_summary)) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        strcmp(toolbar_summary, "Face | Select | World | Median | 0 selected") == 0);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_toolbar_format_options_summary(
            &toolbar,
            toolbar_options_summary,
            sizeof(toolbar_options_summary)) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        strcmp(
            toolbar_options_summary,
            "World | Median | Snap off | X-Ray off") == 0);
    toolbar.orientation_mode = SANDBOX3D_AUTHORING_ORIENTATION_LOCAL;
    toolbar.pivot_mode = SANDBOX3D_AUTHORING_PIVOT_INDIVIDUAL;
    toolbar.snap_enabled = true;
    toolbar.xray_enabled = true;
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_toolbar_format_options_summary(
            &toolbar,
            toolbar_options_summary,
            sizeof(toolbar_options_summary)) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        strcmp(
            toolbar_options_summary,
            "Local | Individual | Snap on | X-Ray on") == 0);

    sandbox3d_editor_ui_state_reset(&state);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_details_footer_reserve(false),
        0.0f,
        0.0001f);
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_details_footer_reserve(true) > 24.0f);

    HENKA_TEST_ASSERT(!state.controls_workspace_expanded);
    HENKA_TEST_ASSERT(state.controls_viewer_expanded);
    HENKA_TEST_ASSERT(state.controls_viewport_expanded);
    HENKA_TEST_ASSERT(!state.controls_viewport_tool_expanded);

    HENKA_TEST_ASSERT(!state.details_overview_expanded);
    HENKA_TEST_ASSERT(state.details_transform_expanded);
    HENKA_TEST_ASSERT(!state.details_materials_expanded);
    HENKA_TEST_ASSERT(!state.details_authoring_expanded);
    HENKA_TEST_ASSERT(!state.details_audio_expanded);
    HENKA_TEST_ASSERT(!state.details_physics_expanded);
    HENKA_TEST_ASSERT(!state.details_interaction_expanded);
    HENKA_TEST_ASSERT(!state.details_actions_expanded);
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_details_group_order_is_valid(
            state.details_group_order));
    HENKA_TEST_ASSERT(
        state.details_group_order[0] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_TRANSFORM);
    HENKA_TEST_ASSERT(
        state.details_group_order[1] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_AUTHORING);
    HENKA_TEST_ASSERT(
        state.details_group_order[2] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_OVERVIEW);
    HENKA_TEST_ASSERT(
        state.details_group_order[
            SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT - 1U] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_HIERARCHY);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_scroll_offset, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_content_height, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.details_scroll_offset, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.scene_objects_actions_scroll_offset, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.details_content_height, 0.0f, 0.0001f);

    HENKA_TEST_ASSERT(
        henka_settings_set_bool(
            settings,
            "ui.controls.main.workspace.expanded",
            true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_settings_set_bool(
            settings,
            "ui.controls.main.viewer.expanded",
            false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_settings_set_bool(
            settings,
            "ui.object_details.actions.expanded",
            true) == HENKA_SUCCESS);

    sandbox3d_editor_ui_state_load(settings, &state);

    HENKA_TEST_ASSERT(state.controls_workspace_expanded);
    HENKA_TEST_ASSERT(!state.controls_viewer_expanded);
    HENKA_TEST_ASSERT(state.controls_viewport_expanded);
    HENKA_TEST_ASSERT(!state.controls_viewport_tool_expanded);
    HENKA_TEST_ASSERT(!state.details_overview_expanded);
    HENKA_TEST_ASSERT(state.details_transform_expanded);
    HENKA_TEST_ASSERT(!state.details_materials_expanded);
    HENKA_TEST_ASSERT(!state.details_physics_expanded);
    HENKA_TEST_ASSERT(!state.details_interaction_expanded);
    HENKA_TEST_ASSERT(state.details_actions_expanded);

    HENKA_TEST_ASSERT(
        henka_settings_set_string(
            settings,
            "ui.controls.main.viewport.expanded",
            "not-a-bool") == HENKA_SUCCESS);
    sandbox3d_editor_ui_state_load(settings, &state);
    HENKA_TEST_ASSERT(state.controls_viewport_expanded);

    sandbox3d_editor_ui_state_reset(&stored);
    stored.controls_workspace_expanded = true;
    stored.controls_viewer_expanded = false;
    stored.controls_viewport_expanded = false;
    stored.controls_viewport_tool_expanded = true;
    stored.details_overview_expanded = false;
    stored.details_transform_expanded = false;
    stored.details_materials_expanded = true;
    stored.details_audio_expanded = true;
    stored.details_physics_expanded = true;
    stored.details_interaction_expanded = true;
    stored.details_actions_expanded = true;
    stored.controls_scroll_offset = 96.0f;
    stored.scene_objects_actions_scroll_offset = 192.0f;
    stored.details_scroll_offset = 144.0f;
    {
        size_t group_position;
        for (group_position = 0U;
             group_position < SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT;
             ++group_position)
        {
            if (stored.details_group_order[group_position] ==
                SANDBOX3D_EDITOR_DETAILS_GROUP_MATERIALS)
            {
                break;
            }
        }
        HENKA_TEST_ASSERT(
            group_position < SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT);
        HENKA_TEST_ASSERT(
            sandbox3d_editor_ui_reorder_details_group(
                &stored,
                group_position,
                0U));
    }
    HENKA_TEST_ASSERT(
        stored.details_group_order[0] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_MATERIALS);
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_reorder_details_group(
            &stored,
            0U,
            SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT - 1U));
    HENKA_TEST_ASSERT(
        stored.details_group_order[
            SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT - 1U] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_MATERIALS);
    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_reorder_details_group(
            &stored,
            SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT,
            0U));
    {
        sandbox3d_editor_ui_state pinned;
        unsigned char display[SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT];
        unsigned char before[SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT];
        sandbox3d_editor_ui_state_reset(&pinned);
        memcpy(before, pinned.details_group_order, sizeof(before));
        HENKA_TEST_ASSERT(sandbox3d_editor_ui_details_display_order(&pinned, true, display));
        HENKA_TEST_ASSERT(display[0] == SANDBOX3D_EDITOR_DETAILS_GROUP_AUTHORING);
        HENKA_TEST_ASSERT(display[1] == SANDBOX3D_EDITOR_DETAILS_GROUP_TRANSFORM);
        HENKA_TEST_ASSERT(!sandbox3d_editor_ui_details_group_can_move(
            &pinned, true, SANDBOX3D_EDITOR_DETAILS_GROUP_AUTHORING, 1));
        HENKA_TEST_ASSERT(!sandbox3d_editor_ui_move_visible_details_group(
            &pinned, true, SANDBOX3D_EDITOR_DETAILS_GROUP_TRANSFORM, -1));
        HENKA_TEST_ASSERT(memcmp(before, pinned.details_group_order, sizeof(before)) == 0);
        HENKA_TEST_ASSERT(sandbox3d_editor_ui_move_visible_details_group(
            &pinned, true, SANDBOX3D_EDITOR_DETAILS_GROUP_TRANSFORM, 1));
        HENKA_TEST_ASSERT(pinned.details_group_order[0] == SANDBOX3D_EDITOR_DETAILS_GROUP_OVERVIEW);
        HENKA_TEST_ASSERT(pinned.details_group_order[1] == SANDBOX3D_EDITOR_DETAILS_GROUP_AUTHORING);
        HENKA_TEST_ASSERT(pinned.details_group_order[2] == SANDBOX3D_EDITOR_DETAILS_GROUP_TRANSFORM);
        for (size_t index = 3U; index < SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT; ++index)
            HENKA_TEST_ASSERT(pinned.details_group_order[index] == before[index]);
        HENKA_TEST_ASSERT(sandbox3d_editor_ui_move_visible_details_group(
            &pinned, true, SANDBOX3D_EDITOR_DETAILS_GROUP_TRANSFORM, -1));
        HENKA_TEST_ASSERT(memcmp(before, pinned.details_group_order, sizeof(before)) == 0);
        HENKA_TEST_ASSERT(sandbox3d_editor_ui_move_visible_details_group(
            &pinned, false, SANDBOX3D_EDITOR_DETAILS_GROUP_AUTHORING, 1));
        HENKA_TEST_ASSERT(pinned.details_group_order[1] == SANDBOX3D_EDITOR_DETAILS_GROUP_OVERVIEW);
        HENKA_TEST_ASSERT(pinned.details_group_order[2] == SANDBOX3D_EDITOR_DETAILS_GROUP_AUTHORING);
        HENKA_TEST_ASSERT(!sandbox3d_editor_ui_move_visible_details_group(
            &pinned, false, (sandbox3d_editor_details_group_id)999, 1));
        HENKA_TEST_ASSERT(!sandbox3d_editor_ui_move_visible_details_group(
            &pinned, false, SANDBOX3D_EDITOR_DETAILS_GROUP_AUTHORING, 2));
    }
    invalid_state = stored;
    invalid_state.details_group_order[1] = invalid_state.details_group_order[0];
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_state_store(
            settings,
            &invalid_state) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_state_store(
            settings,
            &stored) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_settings_get_bool(
            settings,
            "ui.controls.main.workspace.expanded",
            false));
    HENKA_TEST_ASSERT(
        !henka_settings_get_bool(
            settings,
            "ui.controls.main.viewer.expanded",
            true));
    HENKA_TEST_ASSERT(
        !henka_settings_get_bool(
            settings,
            "ui.controls.main.viewport.expanded",
            true));
    HENKA_TEST_ASSERT(
        henka_settings_get_bool(
            settings,
            "ui.controls.main.viewport_tool.expanded",
            false));

    HENKA_TEST_ASSERT(
        !henka_settings_get_bool(
            settings,
            "ui.object_details.overview.expanded",
            true));
    HENKA_TEST_ASSERT(
        !henka_settings_get_bool(
            settings,
            "ui.object_details.transform.expanded",
            true));
    HENKA_TEST_ASSERT(
        henka_settings_get_bool(
            settings,
            "ui.object_details.materials.expanded",
            false));
    HENKA_TEST_ASSERT(
        henka_settings_get_bool(
            settings,
            "ui.object_details.audio.expanded",
            false));
    HENKA_TEST_ASSERT(
        henka_settings_get_bool(
            settings,
            "ui.object_details.physics.expanded",
            false));
    HENKA_TEST_ASSERT(
        henka_settings_get_bool(
            settings,
            "ui.object_details.interaction.expanded",
            false));
    HENKA_TEST_ASSERT(
        henka_settings_get_bool(
            settings,
            "ui.object_details.actions.expanded",
            false));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_settings_get_float(
            settings,
            "ui.controls.scroll.offset",
            0.0f),
        96.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_settings_get_float(
            settings,
            "ui.object_details.scroll.offset",
            0.0f),
        144.0f,
        0.0001f);
    HENKA_TEST_ASSERT(
        henka_settings_get_int(
            settings,
            "ui.object_details.group_order.8",
            -1) == SANDBOX3D_EDITOR_DETAILS_GROUP_MATERIALS);

    sandbox3d_editor_ui_state_load(settings, &state);
    HENKA_TEST_ASSERT(state.details_audio_expanded);
    HENKA_TEST_ASSERT(
        state.details_group_order[
            SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT - 1U] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_MATERIALS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_scroll_offset,
        96.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.details_scroll_offset,
        144.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.scene_objects_actions_scroll_offset,
        192.0f,
        0.0001f);
    HENKA_TEST_ASSERT(
        henka_settings_set_string(
            settings,
            "ui.controls.scroll.offset",
            "-4") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_settings_set_string(
            settings,
            "ui.object_details.scroll.offset",
            "nan") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_settings_set_string(
            settings,
            "ui.scene_objects.actions.scroll.offset",
            "nan") == HENKA_SUCCESS);
    sandbox3d_editor_ui_state_load(settings, &state);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_scroll_offset,
        0.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.details_scroll_offset,
        0.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.scene_objects_actions_scroll_offset,
        0.0f,
        0.0001f);
    HENKA_TEST_ASSERT(
        henka_settings_set_int(
            settings,
            "ui.object_details.group_order.0",
            99) == HENKA_SUCCESS);
    sandbox3d_editor_ui_state_load(settings, &state);
    HENKA_TEST_ASSERT(
        state.details_group_order[0] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_TRANSFORM);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_clamp_scroll(
            40.0f, 200.0f, 100.0f),
        40.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_clamp_scroll(
            140.0f, 200.0f, 100.0f),
        100.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_clamp_scroll(
            20.0f, 80.0f, 100.0f),
        0.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_clamp_scroll(
            -1.0f, 200.0f, 100.0f),
        0.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_clamp_scroll(
            NAN, 200.0f, 100.0f),
        0.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_clamp_scroll(
            20.0f, NAN, 100.0f),
        0.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_clamp_scroll(
            20.0f, 200.0f, 0.0f),
        0.0f,
        0.0001f);

    {
        sandbox3d_editor_scroll_state scroll = {0.0f, 0.0f, 0.0f};
        const float thumb_height =
            sandbox3d_editor_ui_scrollbar_thumb_height(
                400.0f,
                100.0f,
                200.0f);

        sandbox3d_editor_ui_scroll_state_set_content(
            &scroll,
            400.0f,
            100.0f);
        HENKA_TEST_ASSERT(
            sandbox3d_editor_ui_scroll_state_apply_delta(
                &scroll,
                12.5f,
                100.0f));
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 12.5f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(thumb_height, 50.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            sandbox3d_editor_ui_scrollbar_thumb_offset(
                scroll.offset,
                scroll.content_height,
                scroll.viewport_height,
                200.0f,
                thumb_height),
            6.25f,
            0.0001f);
        HENKA_TEST_ASSERT(
            sandbox3d_editor_ui_scroll_state_set_from_scrollbar(
                &scroll,
                150.0f,
                10.0f,
                200.0f,
                thumb_height,
                25.0f));
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 230.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            sandbox3d_editor_ui_scroll_state_apply_delta(
                &scroll,
                1000.0f,
                100.0f));
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 300.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            sandbox3d_editor_ui_scroll_state_apply_delta(
                &scroll,
                -1000.0f,
                100.0f));
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 0.0f, 0.0001f);
        scroll.content_height = 80.0f;
        HENKA_TEST_ASSERT(
            !sandbox3d_editor_ui_scroll_state_apply_delta(
                &scroll,
                24.0f,
                100.0f));
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            sandbox3d_editor_ui_scrollbar_thumb_height(
                80.0f,
                100.0f,
                200.0f),
            0.0f,
            0.0001f);
    }

    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_state_store(
            NULL,
            &stored) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_state_store(
            settings,
            NULL) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_controls_scroll_delta(48.0f, 31.84f),
        3.84f,
        0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_controls_scroll_delta(-48.0f, 31.84f),
        -3.84f,
        0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_controls_scroll_delta(48.0f, 100.0f),
        48.0f,
        0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_controls_scroll_delta(200.0f, 100.0f),
        200.0f,
        0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_controls_scroll_delta(48.0f, 60.0f),
        32.0f,
        0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_scene_objects_scroll_delta(48.0f, 60.0f),
        36.0f,
        0.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        sandbox3d_editor_ui_scene_objects_scroll_delta(200.0f, 100.0f),
        200.0f,
        0.001f);

    state.controls_scroll_offset = 0.0f;
    state.controls_content_height = 300.0f;
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_controls(
            &state,
            100.0f,
            1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_scroll_offset,
        48.0f,
        0.0001f);

    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_controls(
            &state,
            100.0f,
            10));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_scroll_offset,
        200.0f,
        0.0001f);

    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_controls(
            &state,
            100.0f,
            -1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_scroll_offset,
        152.0f,
        0.0001f);

    state.scene_objects_actions_scroll_offset = 0.0f;
    state.scene_objects_actions_content_height = 300.0f;
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_scene_objects_actions_by(
            &state,
            100.0f,
            48.0f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.scene_objects_actions_scroll_offset,
        48.0f,
        0.0001f);
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_scene_objects_actions_by(
            &state,
            100.0f,
            500.0f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.scene_objects_actions_scroll_offset,
        200.0f,
        0.0001f);

    state.controls_scroll_offset = 0.0f;
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_controls(
            &state,
            100.0f,
            -1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_scroll_offset,
        0.0f,
        0.0001f);

    state.controls_scroll_offset = 20.0f;
    state.controls_content_height = 80.0f;
    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_scroll_controls(
            &state,
            100.0f,
            1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_scroll_offset,
        0.0f,
        0.0001f);

    state.controls_scroll_offset = 20.0f;
    state.controls_content_height = 300.0f;
    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_scroll_controls(
            &state,
            NAN,
            1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.controls_scroll_offset,
        0.0f,
        0.0001f);

    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_scroll_controls(
            NULL,
            100.0f,
            1));

    state.controls_workspace_expanded = true;
    state.controls_viewer_expanded = false;
    state.details_actions_expanded = true;
    state.controls_scroll_offset = 120.0f;
    state.controls_content_height = 300.0f;
    state.details_scroll_offset = 80.0f;
    state.details_content_height = 240.0f;
    sandbox3d_editor_ui_state_reset(&state);
    HENKA_TEST_ASSERT(!state.controls_workspace_expanded);
    HENKA_TEST_ASSERT(state.controls_viewer_expanded);
    HENKA_TEST_ASSERT(!state.details_actions_expanded);
    HENKA_TEST_ASSERT(!state.details_audio_expanded);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.controls_scroll_offset, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.controls_content_height, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.details_scroll_offset, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.details_content_height, 0.0f, 0.0001f);

    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_scroll_controls(
            &state,
            100.0f,
            0));

    state.details_scroll_offset = 0.0f;
    state.details_content_height = 260.0f;
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_details(
            &state,
            100.0f,
            1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.details_scroll_offset,
        48.0f,
        0.0001f);

    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_details(
            &state,
            100.0f,
            10));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.details_scroll_offset,
        160.0f,
        0.0001f);

    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_details(
            &state,
            100.0f,
            -1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.details_scroll_offset,
        112.0f,
        0.0001f);

    state.details_scroll_offset = 20.0f;
    state.details_content_height = 80.0f;
    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_scroll_details(
            &state,
            100.0f,
            1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.details_scroll_offset,
        0.0f,
        0.0001f);

    state.details_scroll_offset = 20.0f;
    state.details_content_height = 260.0f;
    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_scroll_details(
            &state,
            NAN,
            1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.details_scroll_offset,
        0.0f,
        0.0001f);

    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_scroll_details(
            NULL,
            100.0f,
            1));

    state.utility_settings_scroll_offset = 0.0f;
    state.utility_settings_content_height = 640.0f;
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_utility_settings(
            &state,
            240.0f,
            1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.utility_settings_scroll_offset,
        48.0f,
        0.0001f);
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_utility_settings(
            &state,
            240.0f,
            20));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.utility_settings_scroll_offset,
        400.0f,
        0.0001f);
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_scroll_utility_settings(
            &state,
            240.0f,
            -1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.utility_settings_scroll_offset,
        352.0f,
        0.0001f);
    state.controls_scroll_offset = 96.0f;
    state.details_scroll_offset = 72.0f;
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_state_store(settings, &state) == HENKA_SUCCESS);
    sandbox3d_editor_ui_state_reset(&stored);
    sandbox3d_editor_ui_state_load(settings, &stored);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        stored.utility_settings_scroll_offset,
        352.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        stored.controls_scroll_offset,
        96.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        stored.details_scroll_offset,
        72.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        stored.utility_settings_content_height,
        0.0f,
        0.0001f);

    state.utility_settings_scroll_offset = 24.0f;
    state.utility_settings_content_height = 120.0f;
    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_scroll_utility_settings(
            &state,
            240.0f,
            1));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.utility_settings_scroll_offset,
        0.0f,
        0.0001f);
    HENKA_TEST_ASSERT(
        !sandbox3d_editor_ui_scroll_utility_settings(
            NULL,
            240.0f,
            1));

    {
        sandbox3d_utility_settings_layout settings_layout;
        sandbox3d_editor_scale_control_layout_desc scale_layout;
        henka_ui_rect settings_viewport = {10.0f, 20.0f, 400.0f, 200.0f};
        henka_ui_rect partial_rect;
        const float boundary_widths[] = {
            112.0f, 127.0f, 128.0f, 183.0f, 184.0f, 231.0f, 232.0f,
            273.0f, 274.0f, 327.0f, 328.0f, 400.0f};
        size_t width_index;
        size_t control_index;

        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_layout_build(
                settings_viewport,
                false,
                false,
                0.0f,
                &settings_layout) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(settings_layout.adjustment_row_count == 1U);
        HENKA_TEST_ASSERT(settings_layout.environment_row_count == 1U);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            settings_layout.content_height,
            836.0f,
            0.0001f);
        HENKA_TEST_ASSERT(
            !sandbox3d_utility_settings_rect_is_fully_visible(
                settings_viewport,
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_SMOOTH]));
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_rect_is_fully_visible(
                settings_viewport,
                settings_layout.scale_bounds));

        /* At 200% UI scale the real 1280x720 package leaves a compact
         * Settings viewport. The scale control must remain fully reachable
         * there so the user can return to a smaller scale. */
        settings_viewport = (henka_ui_rect){409.0f, 302.0f, 193.0f, 32.0f};
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_layout_build(
                settings_viewport,
                false,
                false,
                0.0f,
                &settings_layout) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_rect_is_fully_visible(
                settings_viewport,
                settings_layout.scale_bounds));
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            settings_layout.scale_bounds.height,
            24.0f,
            0.0001f);
        HENKA_TEST_ASSERT(
            sandbox3d_editor_scale_control_layout(
                settings_layout.scale_bounds,
                &scale_layout) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(scale_layout.compact);
        HENKA_TEST_ASSERT(!scale_layout.stacked);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            scale_layout.choices.x,
            settings_viewport.x + SANDBOX3D_EDITOR_SCALE_COMPACT_LABEL_WIDTH,
            0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            scale_layout.choices.width / 4.0f,
            (settings_viewport.width - SANDBOX3D_EDITOR_SCALE_COMPACT_LABEL_WIDTH) / 4.0f,
            0.0001f);
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_rect_is_fully_visible(
                settings_viewport,
                scale_layout.choices));

        settings_viewport = (henka_ui_rect){10.0f, 20.0f, 191.0f, 44.0f};
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_layout_build(
                settings_viewport,
                false,
                false,
                0.0f,
                &settings_layout) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            sandbox3d_editor_scale_control_layout(
                settings_layout.scale_bounds,
                &scale_layout) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!scale_layout.compact);
        HENKA_TEST_ASSERT(scale_layout.stacked);
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_rect_is_fully_visible(
                settings_viewport,
                scale_layout.choices));

        settings_viewport.width = 260.0f;
        settings_viewport.height = 220.0f;
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_layout_build(
                settings_viewport,
                true,
                false,
                0.0f,
                &settings_layout) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(settings_layout.adjustment_row_count == 2U);
        HENKA_TEST_ASSERT(settings_layout.environment_row_count == 2U);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            settings_layout.controls[
                SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_LESS].y -
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_LESS].y,
            30.0f,
            0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            settings_layout.controls[
                SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_PRESET].y -
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_CYCLE].y,
            30.0f,
            0.0001f);
        HENKA_TEST_ASSERT(
            settings_layout.controls[
                SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_MORE].x +
                    settings_layout.controls[
                        SANDBOX3D_UTILITY_SETTINGS_CONTROL_SENSITIVITY_MORE].width <=
                settings_viewport.x + settings_viewport.width);
        HENKA_TEST_ASSERT(
            !sandbox3d_utility_settings_rect_is_fully_visible(
                settings_viewport,
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_SMOOTH]));
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_layout_build(
                settings_viewport,
                true,
                false,
                settings_layout.content_height - settings_viewport.height,
                &settings_layout) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_rect_is_fully_visible(
                settings_viewport,
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_COMPASS_SMOOTH]));
        HENKA_TEST_ASSERT(
            !sandbox3d_utility_settings_rect_is_fully_visible(
                settings_viewport,
                settings_layout.scale_bounds));

        settings_viewport.width = 128.0f;
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_layout_build(
                settings_viewport,
                false,
                false,
                0.0f,
                &settings_layout) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(settings_layout.adjustment_row_count == 2U);
        HENKA_TEST_ASSERT(settings_layout.environment_row_count == 3U);
        HENKA_TEST_ASSERT(
            settings_layout.controls[
                SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_MORE].x +
                    settings_layout.controls[
                        SANDBOX3D_UTILITY_SETTINGS_CONTROL_SPEED_MORE].width <=
                settings_viewport.x + settings_viewport.width);
        partial_rect = settings_layout.controls[
            SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_CYCLE];
        partial_rect.y = settings_viewport.y - 1.0f;
        HENKA_TEST_ASSERT(
            !sandbox3d_utility_settings_rect_is_fully_visible(
                settings_viewport,
                partial_rect));
        settings_viewport.width = 96.0f;
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_layout_build(
                settings_viewport,
                false,
                false,
                0.0f,
                &settings_layout) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(settings_layout.content_height, 0.0f, 0.0001f);

        settings_viewport.x = 0.0f;
        settings_viewport.y = 0.0f;
        settings_viewport.height = 240.0f;
        for (width_index = 0U;
             width_index < sizeof(boundary_widths) / sizeof(boundary_widths[0]);
             ++width_index)
        {
            settings_viewport.width = boundary_widths[width_index];
            HENKA_TEST_ASSERT(
                sandbox3d_utility_settings_layout_build(
                    settings_viewport,
                    true,
                    false,
                    0.0f,
                    &settings_layout) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(
                settings_layout.adjustment_row_count ==
                (settings_viewport.width >= 274.0f ? 1U :
                    settings_viewport.width >= 128.0f ? 2U : 4U));
            HENKA_TEST_ASSERT(
                settings_layout.environment_row_count ==
                (settings_viewport.width >= 328.0f ? 1U :
                    settings_viewport.width >= 232.0f ? 2U : 3U));
            HENKA_TEST_ASSERT(
                settings_layout.exposure_stacked ==
                (settings_viewport.width < 184.0f));
            HENKA_TEST_ASSERT_FLOAT_CLOSE(
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_EXPOSURE_MORE].x,
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_EXPOSURE_LESS].x +
                    (settings_layout.exposure_stacked ? 0.0f : 96.0f),
                0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_EXPOSURE_MORE].y,
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_EXPOSURE_LESS].y +
                    (settings_layout.exposure_stacked ? 30.0f : 0.0f),
                0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(
                settings_layout.rows[
                    SANDBOX3D_UTILITY_SETTINGS_ROW_SENSITIVITY_SPEED].y,
                settings_layout.controls[
                    SANDBOX3D_UTILITY_SETTINGS_CONTROL_EXPOSURE_MORE].y +
                    30.0f,
                0.0001f);
            /* Every weather field and both actions remain in order and
             * within the same scroll authority at every responsive width. */
            HENKA_TEST_ASSERT(settings_layout.weather_heading.y>
                settings_layout.controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_SKY_PRESET].y);
            HENKA_TEST_ASSERT(settings_layout.compass_heading.y>
                settings_layout.controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_CLEAR].y);
            for(size_t weather_field=0U;weather_field<5U;++weather_field)
            {
                const size_t row=(size_t)SANDBOX3D_UTILITY_SETTINGS_ROW_WEATHER_RAIN+weather_field;
                const size_t minus=(size_t)SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_RAIN_LESS+2U*weather_field;
                const henka_ui_rect label=settings_layout.rows[row];
                const henka_ui_rect low=settings_layout.controls[minus],high=settings_layout.controls[minus+1U];
                HENKA_TEST_ASSERT(label.y<=low.y&&low.y<=high.y);
                HENKA_TEST_ASSERT(low.y!=high.y || low.x+low.width<=high.x);
                if(weather_field<4U)
                    HENKA_TEST_ASSERT(high.y+high.height<=settings_layout.rows[row+1U].y);
            }
            const float collapsed_height=settings_layout.content_height;
            HENKA_TEST_ASSERT(settings_layout.weather_precision_toggle.y>
                settings_layout.controls[SANDBOX3D_UTILITY_SETTINGS_CONTROL_WEATHER_CLEAR].y);
            HENKA_TEST_ASSERT(!settings_layout.weather_precision_open&&
                settings_layout.weather_precision_fields[0].width==0.0f);
            HENKA_TEST_ASSERT(sandbox3d_utility_settings_layout_build(
                settings_viewport,true,true,0.0f,&settings_layout)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(settings_layout.weather_precision_open&&
                settings_layout.content_height>collapsed_height);
            for(size_t i=0;i<SANDBOX3D_WEATHER_PRECISION_FIELDS;++i)
            {
                const henka_ui_rect label=settings_layout.weather_precision_labels[i];
                const henka_ui_rect input=settings_layout.weather_precision_fields[i];
                HENKA_TEST_ASSERT(label.y<=input.y&&input.width>0.0f);
                HENKA_TEST_ASSERT(input.x>=settings_viewport.x&&
                    input.x+input.width<=settings_viewport.x+settings_viewport.width);
                HENKA_TEST_ASSERT(label.y!=input.y||label.x+label.width<=input.x);
                if(i+1U<SANDBOX3D_WEATHER_PRECISION_FIELDS)
                    HENKA_TEST_ASSERT(input.y+input.height<=settings_layout.weather_precision_labels[i+1U].y);
            }
            HENKA_TEST_ASSERT(settings_layout.weather_precision_cancel.y+
                settings_layout.weather_precision_cancel.height<settings_layout.compass_heading.y);
            for (control_index = 0U;
                 control_index < SANDBOX3D_UTILITY_SETTINGS_CONTROL_COUNT;
                 ++control_index)
            {
                const henka_ui_rect control = settings_layout.controls[control_index];
                HENKA_TEST_ASSERT(control.x >= settings_viewport.x);
                HENKA_TEST_ASSERT(control.width > 0.0f);
                HENKA_TEST_ASSERT(
                    control.x + control.width <=
                    settings_viewport.x + settings_viewport.width);
            }
        }

        /* Actual 1280x720 dock geometry exposed a fractional right-edge
         * overflow in the precision input even though it looked in bounds
         * after rounding the diagnostic coordinates. */
        settings_viewport=(henka_ui_rect){942.0f,554.86f,304.0f,143.14f};
        HENKA_TEST_ASSERT(sandbox3d_utility_settings_layout_build(
            settings_viewport,false,true,564.0f,&settings_layout)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_utility_settings_rect_is_fully_visible(
            settings_viewport,settings_layout.weather_precision_fields[0]));
        settings_viewport.width = FLT_MAX;
        settings_viewport.x = FLT_MAX;
        HENKA_TEST_ASSERT(
            sandbox3d_utility_settings_layout_build(
                settings_viewport,
                false,
                false,
                0.0f,
                &settings_layout) == HENKA_ERROR_NUMERIC_RANGE);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(settings_layout.content_height, 0.0f, 0.0001f);
    }
    /* The legacy Utility groups must keep their rightmost control reachable
     * in compact panels, and must never submit outside the scroll viewport. */
    {
        const float widths[] = {112.0f, 204.0f, 252.5f, 294.0f, 334.0f, 400.0f};
        size_t index;
        for (index = 0U; index < sizeof(widths) / sizeof(widths[0]); ++index)
        {
            const henka_ui_rect viewport = {17.25f, 40.0f, widths[index], 100.0f};
            const henka_ui_rect original = {viewport.x + 276.0f, 100.0f, 58.0f, 24.0f};
            henka_ui_rect control = sandbox3d_utility_scroll_control_rect(viewport, 334.0f, original);
            HENKA_TEST_ASSERT(sandbox3d_utility_settings_rect_is_fully_visible(viewport, control));
            HENKA_TEST_ASSERT_FLOAT_CLOSE(control.y, original.y, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(control.height, original.height, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(control.x + control.width,
                viewport.x + fminf(viewport.width, 334.0f), 0.0001f);
            control.y = viewport.y - 1.0f;
            HENKA_TEST_ASSERT(!sandbox3d_utility_settings_rect_is_fully_visible(viewport, control));
            control.y = viewport.y + viewport.height - control.height + 1.0f;
            HENKA_TEST_ASSERT(!sandbox3d_utility_settings_rect_is_fully_visible(viewport, control));
        }
        {
            sandbox3d_editor_scroll_state physics = {0.0f, 438.0f, 100.0f};
            sandbox3d_editor_scroll_state help = {0.0f, 222.0f, 100.0f};
            HENKA_TEST_ASSERT(sandbox3d_editor_ui_scroll_state_apply_delta(&physics, 1000.0f, 100.0f));
            HENKA_TEST_ASSERT_FLOAT_CLOSE(physics.offset, 338.0f, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(help.offset, 0.0f, 0.0001f);
            HENKA_TEST_ASSERT(sandbox3d_editor_ui_scroll_state_apply_delta(&help, 1000.0f, 100.0f));
            HENKA_TEST_ASSERT_FLOAT_CLOSE(help.offset, 122.0f, 0.0001f);
            sandbox3d_editor_ui_scroll_state_set_content(&physics, 438.0f, 500.0f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(physics.offset, 0.0f, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(help.offset, 122.0f, 0.0001f);
        }
        HENKA_TEST_ASSERT_FLOAT_CLOSE(sandbox3d_utility_scroll_control_rect(
            (henka_ui_rect){0.0f, 0.0f, 100.0f, 100.0f}, NAN,
            (henka_ui_rect){0.0f, 0.0f, 20.0f, 20.0f}).width, 0.0f, 0.0001f);
    }
    /* Measured controls are kept intact and reflow vertically in narrow
     * Physics QA layouts. Toggle chrome retains its horizontal reserve. */
    {
        const char* const labels[] = {"Enable", "Gravity", "Colliders", "Camera Raycast"};
        const float padding[] = {22.0f, 64.0f, 64.0f, 20.0f};
        henka_ui_context* context = NULL;
        henka_ui_rect controls[4];
        henka_ui_rect viewport = {12.0f, 0.0f, 204.0f, 600.0f};
        float narrow_bottom = 0.0f;
        float wide_bottom = 0.0f;
        size_t index;
        HENKA_TEST_ASSERT(henka_ui_create(&context) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_utility_control_grid_build(context, viewport, 100.0f,
            labels, padding, 4U, controls, &narrow_bottom) == HENKA_SUCCESS);
        for (index = 0U; index < 4U; ++index)
        {
            int width = 0;
            int height = 0;
            HENKA_TEST_ASSERT(henka_ui_measure_text_for_context(context, labels[index], 1.0f,
                &width, &height) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(controls[index].width >= (float)width + padding[index]);
            HENKA_TEST_ASSERT(sandbox3d_utility_settings_rect_is_fully_visible(viewport, controls[index]));
            if (index > 0U)
            {
                HENKA_TEST_ASSERT(controls[index].y >= controls[index - 1U].y + controls[index - 1U].height ||
                    controls[index].x >= controls[index - 1U].x + controls[index - 1U].width);
            }
        }
        HENKA_TEST_ASSERT_FLOAT_CLOSE(narrow_bottom, controls[3].y + controls[3].height, 0.0001f);
        viewport.width = 600.0f;
        HENKA_TEST_ASSERT(sandbox3d_utility_control_grid_build(context, viewport, 100.0f,
            labels, padding, 4U, controls, &wide_bottom) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(wide_bottom < narrow_bottom);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(controls[0].y, controls[3].y, 0.0001f);
        HENKA_TEST_ASSERT(sandbox3d_utility_control_grid_build(context, viewport, NAN,
            labels, padding, 4U, controls, &wide_bottom) == HENKA_ERROR_INVALID_ARGUMENT);
        henka_ui_destroy(context);
    }
    /* Existing installations persisted the former expanded, Overview-first
     * defaults. Migrate only that exact untouched default; retain custom
     * expansion and section-order choices. */
    sandbox3d_editor_ui_state_reset(&legacy_state);
    legacy_state.details_overview_expanded = true;
    legacy_state.details_transform_expanded = true;
    legacy_state.details_materials_expanded = true;
    legacy_state.details_authoring_expanded = true;
    {
        size_t group_index;
        for (group_index = 0U;
             group_index < SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT;
             ++group_index)
        {
            legacy_state.details_group_order[group_index] =
                (unsigned char)group_index;
        }
    }
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_state_store(settings, &legacy_state) ==
            HENKA_SUCCESS);
    sandbox3d_editor_ui_state_load(settings, &state);
    HENKA_TEST_ASSERT(!state.details_overview_expanded);
    HENKA_TEST_ASSERT(state.details_transform_expanded);
    HENKA_TEST_ASSERT(!state.details_materials_expanded);
    HENKA_TEST_ASSERT(!state.details_authoring_expanded);
    HENKA_TEST_ASSERT(
        state.details_group_order[0] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_TRANSFORM);
    HENKA_TEST_ASSERT(
        state.details_group_order[1] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_AUTHORING);
    HENKA_TEST_ASSERT(
        state.details_group_order[2] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_OVERVIEW);

    /* A changed expansion choice prevents the legacy-default migration even
     * when the saved section order still matches the old default. */
    sandbox3d_editor_ui_state_reset(&legacy_state);
    legacy_state.details_overview_expanded = true;
    legacy_state.details_transform_expanded = true;
    legacy_state.details_materials_expanded = true;
    legacy_state.details_authoring_expanded = true;
    legacy_state.details_physics_expanded = true;
    {
        size_t group_index;
        for (group_index = 0U;
             group_index < SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT;
             ++group_index)
        {
            legacy_state.details_group_order[group_index] =
                (unsigned char)group_index;
        }
    }
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_state_store(settings, &legacy_state) ==
            HENKA_SUCCESS);
    sandbox3d_editor_ui_state_load(settings, &state);
    HENKA_TEST_ASSERT(state.details_overview_expanded);
    HENKA_TEST_ASSERT(state.details_transform_expanded);
    HENKA_TEST_ASSERT(state.details_materials_expanded);
    HENKA_TEST_ASSERT(state.details_authoring_expanded);
    HENKA_TEST_ASSERT(state.details_physics_expanded);
    HENKA_TEST_ASSERT(
        state.details_group_order[0] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_OVERVIEW);

    /* A user-reordered legacy layout also retains its old section state. */
    sandbox3d_editor_ui_state_reset(&legacy_state);
    legacy_state.details_overview_expanded = true;
    legacy_state.details_transform_expanded = true;
    legacy_state.details_materials_expanded = true;
    legacy_state.details_authoring_expanded = true;
    {
        size_t group_index;
        for (group_index = 0U;
             group_index < SANDBOX3D_EDITOR_DETAILS_GROUP_COUNT;
             ++group_index)
        {
            legacy_state.details_group_order[group_index] =
                (unsigned char)group_index;
        }
    }
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_reorder_details_group(&legacy_state, 0U, 2U));
    HENKA_TEST_ASSERT(
        sandbox3d_editor_ui_state_store(settings, &legacy_state) ==
            HENKA_SUCCESS);
    sandbox3d_editor_ui_state_load(settings, &state);
    HENKA_TEST_ASSERT(state.details_overview_expanded);
    HENKA_TEST_ASSERT(state.details_transform_expanded);
    HENKA_TEST_ASSERT(state.details_materials_expanded);
    HENKA_TEST_ASSERT(state.details_authoring_expanded);
    HENKA_TEST_ASSERT(
        state.details_group_order[0] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_TRANSFORM);
    HENKA_TEST_ASSERT(
        state.details_group_order[1] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_MATERIALS);
    HENKA_TEST_ASSERT(
        state.details_group_order[2] ==
            SANDBOX3D_EDITOR_DETAILS_GROUP_OVERVIEW);

    henka_settings_destroy(settings);
}

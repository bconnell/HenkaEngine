#include <henka/action.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Selection failed at %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main(void)
{
    henka_scene* scene = NULL;
    henka_action_context* ctx = NULL;
    henka_entity active = HENKA_INVALID_ENTITY;
    CHECK(henka_scene_create(&scene) == HENKA_SUCCESS);
    CHECK(henka_action_context_create(&ctx) == HENKA_SUCCESS);
    CHECK(henka_action_context_set_scene(ctx, scene) == HENKA_SUCCESS);
    const henka_entity a = henka_scene_create_entity(scene);
    const henka_entity b = henka_scene_create_entity(scene);
    const henka_entity c = henka_scene_create_entity(scene);
    CHECK(henka_action_select(ctx, a, HENKA_SELECT_REPLACE, false, &active) == HENKA_SUCCESS);
    CHECK(active == a);
    henka_memory_test_fail_after(0);
    CHECK(henka_action_select(ctx, b, HENKA_SELECT_ADD, true, &active) == HENKA_SUCCESS);
    CHECK(active == b && !henka_action_is_selected(ctx, b));
    CHECK(henka_action_select(ctx, b, HENKA_SELECT_ADD, false, &active) == HENKA_ERROR_OUT_OF_MEMORY);
    henka_memory_test_disable_failures();
    CHECK(henka_action_context_get_selected_entity(ctx) == a && !henka_action_is_selected(ctx, b));
    CHECK(henka_action_select(ctx, b, HENKA_SELECT_ADD, false, &active) == HENKA_SUCCESS);
    CHECK(henka_action_select(ctx, a, HENKA_SELECT_ADD, false, &active) == HENKA_SUCCESS);
    CHECK(active == a && henka_action_is_selected(ctx, b));
    CHECK(henka_action_select(ctx, a, HENKA_SELECT_TOGGLE, false, &active) == HENKA_SUCCESS);
    CHECK(active == HENKA_INVALID_ENTITY && !henka_action_is_selected(ctx, a));
    CHECK(henka_action_is_selected(ctx, b));
    CHECK(henka_action_select(ctx, c, HENKA_SELECT_ADD, false, &active) == HENKA_SUCCESS);
    CHECK(henka_action_select(ctx, b, HENKA_SELECT_TOGGLE, false, &active) == HENKA_SUCCESS);
    CHECK(active == c && !henka_action_is_selected(ctx, b));
    CHECK(henka_action_select(ctx, b, HENKA_SELECT_ADD, false, &active) == HENKA_SUCCESS);
    henka_scene_destroy_entity(scene, c);
    CHECK(!henka_action_is_selected(ctx, c));
    CHECK(henka_action_context_set_scene(ctx, scene) == HENKA_SUCCESS);
    CHECK(!henka_action_is_selected(ctx, b));
    henka_action_request request = {0};
    henka_action_result result = {0};
    request.command = HENKA_ACTION_COMMAND_ADD_TO_SELECTION;
    request.params.entity.entity = b;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    request.params.entity.entity = a;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(result.selected_entity == a && henka_action_is_selected(ctx, b));
    request.command = HENKA_ACTION_COMMAND_HIDE_OBJECT;
    request.params.entity.entity = b;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(result.selected_entity == a && !henka_action_is_selected(ctx, b));
    request.command = HENKA_ACTION_COMMAND_ADD_TO_SELECTION;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && !result.success);
    CHECK(result.status == HENKA_ACTION_STATUS_TARGET_HIDDEN);
    request.command = HENKA_ACTION_COMMAND_SHOW_OBJECT;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(!henka_action_is_selected(ctx, b));
    request.command = HENKA_ACTION_COMMAND_TOGGLE_SELECTION;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(result.selected_entity == b && henka_action_is_selected(ctx, a));
    request.command = HENKA_ACTION_COMMAND_SELECT_OBJECT;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(result.selected_entity == b && !henka_action_is_selected(ctx, a));
    request.command = HENKA_ACTION_COMMAND_DELETE_OBJECT;
    CHECK(henka_action_validate(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(result.selected_entity == HENKA_INVALID_ENTITY);
    CHECK(henka_scene_is_entity_valid(scene, b) && henka_action_is_selected(ctx, b));
    request.command = HENKA_ACTION_COMMAND_HIDE_OBJECT;
    CHECK(henka_action_validate(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(result.selected_entity == HENKA_INVALID_ENTITY);
    CHECK(henka_scene_is_entity_visible(scene, b) && henka_action_is_selected(ctx, b));
    request.command = HENKA_ACTION_COMMAND_SHOW_OBJECT;
    CHECK(henka_action_validate(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(result.selected_entity == b);
    request.command = HENKA_ACTION_COMMAND_CLEAR_SELECTION;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(!henka_action_is_selected(ctx, b));

    /* Direct scene visibility changes must have the same selection effect as
     * an action command, even if no query occurs while the object is hidden. */
    CHECK(henka_action_select(ctx, a, HENKA_SELECT_REPLACE, false, &active) == HENKA_SUCCESS);
    CHECK(henka_action_select(ctx, b, HENKA_SELECT_ADD, false, &active) == HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_visible(scene, a, true) == HENKA_SUCCESS);
    CHECK(henka_action_is_selected(ctx, a)); /* identical visibility is a no-op */
    CHECK(henka_scene_set_entity_visible(scene, a, false) == HENKA_SUCCESS);
    CHECK(!henka_action_is_selected(ctx, a));
    CHECK(henka_scene_set_entity_visible(scene, a, true) == HENKA_SUCCESS);
    CHECK(!henka_action_is_selected(ctx, a)); /* no ghost membership */
    CHECK(henka_action_context_get_selected_entity(ctx) == b);
    CHECK(henka_action_select(ctx, a, HENKA_SELECT_ADD, false, &active) == HENKA_SUCCESS);
    CHECK(henka_action_is_selected(ctx, b));
    CHECK(henka_scene_set_entity_visible(scene, a, false) == HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_visible(scene, a, true) == HENKA_SUCCESS);
    CHECK(henka_action_context_get_selected_entity(ctx) == HENKA_INVALID_ENTITY);
    CHECK(!henka_action_is_selected(ctx, a) && henka_action_is_selected(ctx, b));
    henka_action_scene_summary summary = {0};
    CHECK(henka_action_get_scene_summary(ctx, &summary) == HENKA_SUCCESS);
    CHECK(summary.selected_entity == HENKA_INVALID_ENTITY);
    request.command = HENKA_ACTION_COMMAND_GET_SELECTED_OBJECT;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && !result.success);

    /* Single and batch presentation transactions use the same visibility
     * authority. Unrelated transform updates never invalidate selection. */
    CHECK(henka_action_select(ctx, a, HENKA_SELECT_ADD, false, &active) == HENKA_SUCCESS);
    CHECK(henka_scene_translate_entity(scene, b, (henka_vec3){1.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    CHECK(henka_action_is_selected(ctx, b));
    henka_scene_object_info info = {0};
    henka_scene_entity_presentation_update update = {0};
    CHECK(henka_scene_get_entity_info(scene, b, &info) == HENKA_SUCCESS);
    update.name = info.name;
    update.transform = info.transform;
    CHECK(henka_scene_get_entity_interaction(scene, b, &update.interaction) == HENKA_SUCCESS);
    update.visible = false;
    CHECK(henka_scene_apply_entity_presentation(scene, b, &update) == HENKA_SUCCESS);
    update.visible = true;
    CHECK(henka_scene_apply_entity_presentation_batch(scene, &b, &update, 1U) == HENKA_SUCCESS);
    CHECK(!henka_action_is_selected(ctx, b));
    CHECK(henka_action_select(ctx, b, HENKA_SELECT_ADD, false, &active) == HENKA_SUCCESS);
    update.visible = false;
    CHECK(henka_scene_apply_entity_local_presentation_batch(scene, &b, &update, 1U) == HENKA_SUCCESS);
    update.visible = true;
    CHECK(henka_scene_apply_entity_local_presentation_batch(scene, &b, &update, 1U) == HENKA_SUCCESS);
    CHECK(henka_action_context_get_selected_entity(ctx) == HENKA_INVALID_ENTITY);
    CHECK(henka_action_is_selected(ctx, a) && !henka_action_is_selected(ctx, b));
    CHECK(henka_action_select(ctx, b, HENKA_SELECT_ADD, false, &active) == HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_flags(scene, a, HENKA_SCENE_ENTITY_FLAG_HELPER) == HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_flags(scene, a, HENKA_SCENE_ENTITY_FLAG_NONE) == HENKA_SUCCESS);
    CHECK(!henka_action_is_selected(ctx, a) && henka_action_is_selected(ctx, b));
    /* Existing explicit hidden-row inspection remains valid, but a later
     * external eligibility change invalidates the selected record. */
    CHECK(henka_scene_set_entity_visible(scene, a, false) == HENKA_SUCCESS);
    request.command = HENKA_ACTION_COMMAND_SELECT_OBJECT;
    request.params.entity.entity = a;
    CHECK(henka_action_execute(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(henka_action_context_get_selected_entity(ctx) == a);
    CHECK(henka_scene_set_entity_visible(scene, a, false) == HENKA_SUCCESS);
    CHECK(henka_action_is_selected(ctx, a));
    request.command = HENKA_ACTION_COMMAND_SHOW_OBJECT;
    CHECK(henka_action_validate(ctx, &request, &result) == HENKA_SUCCESS && result.success);
    CHECK(result.selected_entity == HENKA_INVALID_ENTITY);
    CHECK(!henka_scene_is_entity_visible(scene, a) && henka_action_is_selected(ctx, a));
    CHECK(henka_scene_set_entity_visible(scene, a, true) == HENKA_SUCCESS);
    CHECK(henka_action_context_get_selected_entity(ctx) == HENKA_INVALID_ENTITY);
    CHECK(henka_scene_get_entity_selection_revision(scene, c) == 0U);
    henka_action_context_destroy(ctx);
    henka_scene_destroy(scene);
    CHECK(!henka_memory_get_allocation_count());
    return 0;
}

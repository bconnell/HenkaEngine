#include <stdio.h>
#include <math.h>
#include <string.h>

#include <henka/core.h>
#include <henka/scene.h>

#include "../examples/sandbox3d/game_authoring.h"

int main(void)
{
    const char* relative_path = "game_authoring_hierarchy.hscene";
    henka_scene* scene = NULL;
    sandbox3d_game_authoring* authoring = NULL;
    henka_entity parent = HENKA_INVALID_ENTITY;
    henka_entity parent_b = HENKA_INVALID_ENTITY;
    henka_entity parent_c = HENKA_INVALID_ENTITY;
    henka_entity child = HENKA_INVALID_ENTITY;
    henka_entity cycle_parent = HENKA_INVALID_ENTITY;
    henka_entity history_runtime_parent = HENKA_INVALID_ENTITY;
    henka_scene_document_id parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id duplicate_parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id parent_b_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id parent_c_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id duplicate_child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object child_object;
    henka_scene_document_object before_history_object;
    henka_scene_document_object after_history_object;
    henka_scene_document_object restored_history_object;
    henka_scene_document_object authored_history_object;
    henka_transform child_world;
    henka_transform history_runtime_transform;
    henka_transform parent_transform = henka_transform_identity();
    henka_transform child_transform = henka_transform_identity();
    int result = 1;

    parent_transform.position = (henka_vec3){8.0f, 1.0f, -4.0f};
    child_transform.position = (henka_vec3){1.0f, 2.0f, 3.0f};
    if (henka_scene_create(&scene) != HENKA_SUCCESS ||
        (child = henka_scene_create_entity_named(scene, "Child Registered First")) ==
            HENKA_INVALID_ENTITY ||
        (parent = henka_scene_create_entity_named(scene, "Parent Registered Recursively")) ==
            HENKA_INVALID_ENTITY ||
        (parent_b = henka_scene_create_entity_named(scene, "Second Parent")) ==
            HENKA_INVALID_ENTITY ||
        (parent_c = henka_scene_create_entity_named(scene, "Deleted Parent")) ==
            HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_transform(scene, parent, parent_transform) != HENKA_SUCCESS ||
        henka_scene_set_entity_transform(scene, child, child_transform) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(
            scene,
            child,
            parent,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_create(scene, relative_path, &authoring) != HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring hierarchy test failed during setup\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_register_entity(
            authoring, child, &child_id) != HENKA_SUCCESS ||
        child_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_register_entity(
            authoring, parent, &parent_id) != HENKA_SUCCESS ||
        parent_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &child_object) != HENKA_SUCCESS ||
        duplicate_child_id != child_id ||
        child_object.parent_id != parent_id)
    {
        fprintf(stderr, "game authoring hierarchy test failed during child-first registration\n");
        goto cleanup;
    }

    {
        henka_entity helper=henka_scene_create_entity_named(scene,"Editor-only helper");
        henka_entity enumerated=HENKA_INVALID_ENTITY;
        henka_scene_document_object record={0};
        const size_t authored=sandbox3d_game_authoring_get_object_count(authoring);
        bool saw_parent=false,saw_child=false;
        if (helper==HENKA_INVALID_ENTITY ||
            henka_scene_set_entity_flags(scene,helper,HENKA_SCENE_ENTITY_FLAG_HELPER)!=HENKA_SUCCESS ||
            authored!=2U || sandbox3d_game_authoring_has_authored_camera(authoring))
            goto cleanup;
        for (size_t i=0;i<authored;++i)
        {
            if (sandbox3d_game_authoring_get_object_at(authoring,i,&enumerated,&record)!=HENKA_SUCCESS ||
                enumerated==helper)
                goto cleanup;
            if (enumerated==parent && record.id==parent_id) saw_parent=true;
            if (enumerated==child && record.id==child_id) saw_child=true;
        }
        const henka_scene_document_id previous=record.id;
        if (!saw_parent || !saw_child ||
            sandbox3d_game_authoring_get_object_at(authoring,authored,&enumerated,&record)==HENKA_SUCCESS ||
            enumerated!=HENKA_INVALID_ENTITY || record.id!=previous)
            goto cleanup;
        henka_scene_destroy_entity(scene,helper);
    }

    if (sandbox3d_game_authoring_register_entity(
            authoring, parent, &duplicate_parent_id) != HENKA_SUCCESS ||
        duplicate_parent_id != parent_id ||
        sandbox3d_game_authoring_register_entity(
            authoring, child, &duplicate_child_id) != HENKA_SUCCESS ||
        duplicate_child_id != child_id)
    {
        fprintf(stderr, "game authoring hierarchy test failed during idempotent registration\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_register_entity(
            authoring, parent_b, &parent_b_id) != HENKA_SUCCESS ||
        parent_b_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_register_entity(
            authoring, parent_c, &parent_c_id) != HENKA_SUCCESS ||
        parent_c_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_reparent_entity(
            authoring,
            child,
            parent_b,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, child, &child_world) != HENKA_SUCCESS ||
        fabsf(child_world.position.x - child_transform.position.x) > 0.0001f ||
        fabsf(child_world.position.y - child_transform.position.y) > 0.0001f ||
        fabsf(child_world.position.z - child_transform.position.z) > 0.0001f ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &child_object) != HENKA_SUCCESS ||
        duplicate_child_id != child_id ||
        child_object.parent_id != parent_b_id ||
        sandbox3d_game_authoring_unparent_entity(
            authoring,
            child,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, child, &child_world) != HENKA_SUCCESS ||
        fabsf(child_world.position.x - child_transform.position.x) > 0.0001f ||
        fabsf(child_world.position.y - child_transform.position.y) > 0.0001f ||
        fabsf(child_world.position.z - child_transform.position.z) > 0.0001f ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &child_object) != HENKA_SUCCESS ||
        duplicate_child_id != child_id ||
        child_object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_reparent_entity(
            authoring,
            child,
            parent_b,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_unparent_entity(
            authoring,
            child,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring hierarchy test failed during reparent/unparent\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_reparent_entity(
            authoring,
            child,
            parent,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_reparent_entity(
            authoring,
            parent,
            child,
            HENKA_SCENE_PARENT_KEEP_WORLD) == HENKA_SUCCESS ||
        henka_scene_get_entity_parent(scene, child, &cycle_parent) != HENKA_SUCCESS ||
        cycle_parent != parent ||
        henka_scene_get_entity_parent(scene, parent, &cycle_parent) != HENKA_SUCCESS ||
        cycle_parent != HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_unparent_entity(
            authoring,
            child,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring hierarchy test accepted a cycle\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &before_history_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_reparent_entity(
            authoring,
            child,
            parent_b,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &after_history_object) != HENKA_SUCCESS ||
        after_history_object.parent_id != parent_b_id ||
        !sandbox3d_game_authoring_can_undo(authoring) ||
        sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            scene, child, &history_runtime_parent) != HENKA_SUCCESS ||
        history_runtime_parent != HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &restored_history_object) != HENKA_SUCCESS ||
        restored_history_object.parent_id != before_history_object.parent_id ||
        fabsf(restored_history_object.transform.position.x -
            before_history_object.transform.position.x) > 0.0001f ||
        fabsf(restored_history_object.transform.position.y -
            before_history_object.transform.position.y) > 0.0001f ||
        fabsf(restored_history_object.transform.position.z -
            before_history_object.transform.position.z) > 0.0001f ||
        !sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_redo(authoring) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            scene, child, &history_runtime_parent) != HENKA_SUCCESS ||
        history_runtime_parent != parent_b ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &restored_history_object) != HENKA_SUCCESS ||
        restored_history_object.parent_id != after_history_object.parent_id ||
        !sandbox3d_game_authoring_can_undo(authoring) ||
        sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring hierarchy history test failed\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &authored_history_object) != HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring generic history test failed during capture\n");
        goto cleanup;
    }
    authored_history_object.transform.position.x += 2.5f;
    if (snprintf(
            authored_history_object.name,
            sizeof(authored_history_object.name),
            "Authored history rename") < 0 ||
        sandbox3d_game_authoring_update_object_for_entity(
            authoring,
            child,
            &authored_history_object) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(
            scene, child, &history_runtime_transform) != HENKA_SUCCESS ||
        fabsf(history_runtime_transform.position.x -
            authored_history_object.transform.position.x) > 0.0001f ||
        !sandbox3d_game_authoring_can_undo(authoring) ||
        sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &restored_history_object) != HENKA_SUCCESS ||
        strcmp(restored_history_object.name, before_history_object.name) != 0 ||
        henka_scene_get_entity_transform(
            scene, child, &history_runtime_transform) != HENKA_SUCCESS ||
        fabsf(history_runtime_transform.position.x -
            before_history_object.transform.position.x) > 0.0001f ||
        !sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_redo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &restored_history_object) != HENKA_SUCCESS ||
        strcmp(restored_history_object.name, "Authored history rename") != 0 ||
        henka_scene_get_entity_transform(
            scene, child, &history_runtime_transform) != HENKA_SUCCESS ||
        fabsf(history_runtime_transform.position.x -
            authored_history_object.transform.position.x) > 0.0001f ||
        sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring generic object history test failed\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_reparent_entity(
            authoring,
            child,
            parent_b,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_unparent_entity(
            authoring,
            child,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        !sandbox3d_game_authoring_can_undo(authoring) ||
        sandbox3d_game_authoring_undo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &restored_history_object) != HENKA_SUCCESS ||
        restored_history_object.parent_id != parent_b_id ||
        !sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_redo(authoring) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &restored_history_object) != HENKA_SUCCESS ||
        restored_history_object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        fprintf(stderr, "game authoring unparent history test failed\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_reparent_entity(
            authoring,
            child,
            parent_c,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring hierarchy test failed to establish deleted-parent case\n");
        goto cleanup;
    }
    henka_scene_destroy_entity(scene, parent_c);
    if (sandbox3d_game_authoring_unregister_entity(authoring, parent_c) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &child_object) != HENKA_SUCCESS ||
        duplicate_child_id != child_id ||
        child_object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        sandbox3d_game_authoring_reparent_entity(
            authoring,
            child,
            parent_c,
            HENKA_SCENE_PARENT_KEEP_WORLD) == HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring hierarchy test accepted a deleted parent\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_reparent_entity(
            authoring,
            child,
            child,
            HENKA_SCENE_PARENT_KEEP_WORLD) == HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, child, &duplicate_child_id, &child_object) != HENKA_SUCCESS ||
        duplicate_child_id != child_id ||
        child_object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        fprintf(stderr, "game authoring hierarchy test accepted invalid self-parenting\n");
        goto cleanup;
    }

    if (sandbox3d_game_authoring_unregister_entity(authoring, child) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_can_undo(authoring) ||
        sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_undo(authoring) == HENKA_SUCCESS)
    {
        fprintf(stderr, "game authoring history invalidation test failed\n");
        goto cleanup;
    }

    result = 0;

cleanup:
    remove(relative_path);
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    return result;
}

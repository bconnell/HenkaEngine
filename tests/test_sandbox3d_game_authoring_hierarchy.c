#include <stdio.h>
#include <math.h>
#include <string.h>

#include <henka/core.h>
#include <henka/scene.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"

#include "../examples/sandbox3d/game_authoring.h"

/* Canonical world records must follow the live hierarchy, including the
 * history baseline of a later child edit or Keep World detach. */
static bool hierarchy_pose_close(henka_transform left, henka_transform right)
{
    return fabsf(left.position.x-right.position.x)<0.0001f &&
        fabsf(left.position.y-right.position.y)<0.0001f &&
        fabsf(left.position.z-right.position.z)<0.0001f &&
        fabsf(left.rotation.x-right.rotation.x)<0.0001f &&
        fabsf(left.rotation.y-right.rotation.y)<0.0001f &&
        fabsf(left.rotation.z-right.rotation.z)<0.0001f &&
        fabsf(left.rotation.w-right.rotation.w)<0.0001f &&
        fabsf(left.scale.x-right.scale.x)<0.0001f &&
        fabsf(left.scale.y-right.scale.y)<0.0001f &&
        fabsf(left.scale.z-right.scale.z)<0.0001f;
}

static bool hierarchy_record_matches(
    sandbox3d_game_authoring* authoring, henka_scene* scene,
    henka_entity entity, henka_scene_document_id expected_id)
{
    henka_transform world;
    henka_scene_document_id id;
    henka_scene_document_object object;
    return henka_scene_get_entity_world_transform(scene,entity,&world)==HENKA_SUCCESS &&
        sandbox3d_game_authoring_get_object_for_entity(authoring,entity,&id,&object)==HENKA_SUCCESS &&
        id==expected_id && hierarchy_pose_close(world,object.transform);
}

static bool hierarchy_subtree_transaction_test(void)
{
#define HIERARCHY_CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"subtree transaction failed at %d: %s\n",__LINE__,#condition); \
    goto cleanup; } } while(0)
    const size_t allocation_baseline=henka_memory_get_allocation_count();
    henka_scene* scene=NULL;
    sandbox3d_game_authoring* authoring=NULL;
    henka_entity entities[4]={0},actual_parent;
    henka_scene_document_id ids[4]={0},id;
    const char* names[]={"Assembly root","Operand A","Nested operand","Unrelated root"};
    henka_scene_document_object candidate, before[4], current;
    henka_transform world, original_child;
    size_t failures=0U;
    bool success=false,committed=false;
    HIERARCHY_CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    for(size_t i=0U;i<4U;++i)
    {
        henka_transform transform=henka_transform_identity();
        transform.position.x=(float)i;
        entities[i]=henka_scene_create_entity_named(scene,names[i]);
        HIERARCHY_CHECK(entities[i]!=HENKA_INVALID_ENTITY);
        HIERARCHY_CHECK(henka_scene_set_entity_transform(scene,entities[i],transform)==HENKA_SUCCESS);
    }
    HIERARCHY_CHECK(sandbox3d_game_authoring_create(scene,"subtree_transaction.hscene",&authoring)==HENKA_SUCCESS);
    for(size_t i=0U;i<4U;++i)
        HIERARCHY_CHECK(sandbox3d_game_authoring_register_entity(authoring,entities[i],&ids[i])==HENKA_SUCCESS);
    HIERARCHY_CHECK(sandbox3d_game_authoring_reparent_entity(authoring,entities[1],entities[0],HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    HIERARCHY_CHECK(sandbox3d_game_authoring_reparent_entity(authoring,entities[2],entities[1],HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    HIERARCHY_CHECK(sandbox3d_game_authoring_get_object_for_entity(authoring,entities[0],&id,&candidate)==HENKA_SUCCESS);
    candidate.transform.position.x=10.0f;
    candidate.transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,0,1},HENKA_PI*0.5f);
    candidate.transform.scale=(henka_vec3){2,2,2};
    HIERARCHY_CHECK(sandbox3d_game_authoring_update_object_for_entity(authoring,entities[0],&candidate)==HENKA_SUCCESS);
    for(size_t i=0U;i<4U;++i)
        HIERARCHY_CHECK(hierarchy_record_matches(authoring,scene,entities[i],ids[i]));
    HIERARCHY_CHECK(henka_scene_get_entity_world_transform(scene,entities[2],&world)==HENKA_SUCCESS);
    HIERARCHY_CHECK(fabsf(world.position.x-10.0f)<0.0001f && fabsf(world.position.y-4.0f)<0.0001f);
    HIERARCHY_CHECK(henka_scene_get_entity_world_transform(scene,entities[1],&original_child)==HENKA_SUCCESS);
    HIERARCHY_CHECK(sandbox3d_game_authoring_get_object_for_entity(authoring,entities[1],&id,&candidate)==HENKA_SUCCESS);
    memcpy(candidate.name,"Renamed operand",sizeof("Renamed operand"));
    HIERARCHY_CHECK(sandbox3d_game_authoring_update_object_for_entity(authoring,entities[1],&candidate)==HENKA_SUCCESS);
    HIERARCHY_CHECK(henka_scene_get_entity_world_transform(scene,entities[1],&world)==HENKA_SUCCESS && hierarchy_pose_close(world,original_child));
    HIERARCHY_CHECK(sandbox3d_game_authoring_unparent_entity(authoring,entities[1],HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    HIERARCHY_CHECK(sandbox3d_game_authoring_undo(authoring)==HENKA_SUCCESS);
    HIERARCHY_CHECK(henka_scene_get_entity_parent(scene,entities[1],&actual_parent)==HENKA_SUCCESS && actual_parent==entities[0]);
    HIERARCHY_CHECK(henka_scene_get_entity_world_transform(scene,entities[1],&world)==HENKA_SUCCESS && hierarchy_pose_close(world,original_child));
    HIERARCHY_CHECK(sandbox3d_game_authoring_redo(authoring)==HENKA_SUCCESS);
    HIERARCHY_CHECK(henka_scene_get_entity_parent(scene,entities[1],&actual_parent)==HENKA_SUCCESS && actual_parent==HENKA_INVALID_ENTITY);
    HIERARCHY_CHECK(henka_scene_get_entity_world_transform(scene,entities[1],&world)==HENKA_SUCCESS && hierarchy_pose_close(world,original_child));
    HIERARCHY_CHECK(sandbox3d_game_authoring_undo(authoring)==HENKA_SUCCESS);
    HIERARCHY_CHECK(sandbox3d_game_authoring_get_object_for_entity(authoring,entities[1],&id,&candidate)==HENKA_SUCCESS);
    candidate.transform.position.z=3.0f;
    HIERARCHY_CHECK(sandbox3d_game_authoring_update_object_for_entity(authoring,entities[1],&candidate)==HENKA_SUCCESS);
    HIERARCHY_CHECK(hierarchy_record_matches(authoring,scene,entities[2],ids[2]));
    HIERARCHY_CHECK(henka_scene_get_entity_world_transform(scene,entities[2],&world)==HENKA_SUCCESS && fabsf(world.position.z-3.0f)<0.0001f);
    for(size_t i=0U;i<4U;++i)
        HIERARCHY_CHECK(sandbox3d_game_authoring_get_object_for_entity(authoring,entities[i],&id,&before[i])==HENKA_SUCCESS && id==ids[i]);
    candidate=before[0];candidate.transform.position.x=20.0f;
    const size_t allocated=henka_memory_get_allocation_count();
    const uint64_t revision=henka_scene_get_render_revision(scene);
    const bool had_undo=sandbox3d_game_authoring_can_undo(authoring);
    const bool had_redo=sandbox3d_game_authoring_can_redo(authoring);
    /* Fail each allocation in the candidate preparation until the first
     * complete success. No publication, history or resource leak on failure. */
    for(size_t attempt=0U;attempt<256U;++attempt)
    {
        henka_memory_test_fail_after(attempt);
        const henka_result result=sandbox3d_game_authoring_update_object_for_entity(authoring,entities[0],&candidate);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS)
        {
            committed=true;
            break;
        }
        ++failures;
        HIERARCHY_CHECK(henka_memory_get_allocation_count()==allocated);
        HIERARCHY_CHECK(henka_scene_get_render_revision(scene)==revision);
        HIERARCHY_CHECK(sandbox3d_game_authoring_can_undo(authoring)==had_undo && sandbox3d_game_authoring_can_redo(authoring)==had_redo);
        for(size_t i=0U;i<4U;++i)
        {
            HIERARCHY_CHECK(sandbox3d_game_authoring_get_object_for_entity(authoring,entities[i],&id,&current)==HENKA_SUCCESS && id==ids[i]);
            HIERARCHY_CHECK(memcmp(&current,&before[i],sizeof(current))==0);
            HIERARCHY_CHECK(hierarchy_record_matches(authoring,scene,entities[i],ids[i]));
        }
    }
    HIERARCHY_CHECK(committed && failures>0U);
    for(size_t i=0U;i<4U;++i)
        HIERARCHY_CHECK(hierarchy_record_matches(authoring,scene,entities[i],ids[i]));
    HIERARCHY_CHECK(sandbox3d_game_authoring_get_object_for_entity(authoring,entities[3],&id,&current)==HENKA_SUCCESS && memcmp(&current,&before[3],sizeof(current))==0);
    const uint64_t committed_revision=henka_scene_get_render_revision(scene);
    henka_memory_test_fail_after(0U);
    const henka_result failed_undo=sandbox3d_game_authoring_undo(authoring);
    henka_memory_test_disable_failures();
    HIERARCHY_CHECK(failed_undo==HENKA_ERROR_OUT_OF_MEMORY);
    HIERARCHY_CHECK(henka_scene_get_render_revision(scene)==committed_revision && !sandbox3d_game_authoring_can_redo(authoring));
    for(size_t i=0U;i<4U;++i)
        HIERARCHY_CHECK(hierarchy_record_matches(authoring,scene,entities[i],ids[i]));
    HIERARCHY_CHECK(sandbox3d_game_authoring_undo(authoring)==HENKA_SUCCESS);
    for(size_t i=0U;i<4U;++i)
    {
        HIERARCHY_CHECK(hierarchy_record_matches(authoring,scene,entities[i],ids[i]));
        HIERARCHY_CHECK(sandbox3d_game_authoring_get_object_for_entity(authoring,entities[i],&id,&current)==HENKA_SUCCESS);
        HIERARCHY_CHECK(hierarchy_pose_close(current.transform,before[i].transform));
    }
    const uint64_t undone_revision=henka_scene_get_render_revision(scene);
    henka_memory_test_fail_after(0U);
    const henka_result failed_redo=sandbox3d_game_authoring_redo(authoring);
    henka_memory_test_disable_failures();
    HIERARCHY_CHECK(failed_redo==HENKA_ERROR_OUT_OF_MEMORY);
    HIERARCHY_CHECK(henka_scene_get_render_revision(scene)==undone_revision && sandbox3d_game_authoring_can_redo(authoring));
    for(size_t i=0U;i<4U;++i)
        HIERARCHY_CHECK(hierarchy_record_matches(authoring,scene,entities[i],ids[i]));
    HIERARCHY_CHECK(sandbox3d_game_authoring_redo(authoring)==HENKA_SUCCESS);
    for(size_t i=0U;i<4U;++i)
        HIERARCHY_CHECK(hierarchy_record_matches(authoring,scene,entities[i],ids[i]));
    printf("subtree transform transaction: %zu allocation failures preserved all records, live poses and history; undo/redo OOM preserved history and revision\n",failures);
    success=true;
cleanup:
    henka_memory_test_disable_failures();
    sandbox3d_game_authoring_destroy(authoring);
    henka_scene_destroy(scene);
    return success && henka_memory_get_allocation_count()==allocation_baseline;
#undef HIERARCHY_CHECK
}

int main(void)
{
    if (!hierarchy_subtree_transaction_test()) return 1;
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

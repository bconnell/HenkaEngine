#include "test_suite.h"

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <henka/core.h>
#include <henka/assets.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/mesh.h>
#include <henka/persistence.h>
#include <henka/prefab.h>
#include <henka/scene.h>

#include "../engine/src/core/checked.h"
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/henka_internal.h"
#include "../engine/src/scene/scene_internal.h"

static void henka_test_sprite_prefab_capture_guard(void)
{
    henka_scene* scene = NULL;
    henka_prefab* prefab = NULL;
    henka_entity root, child;
    const henka_scene_sprite2d sprite = {
        {64,64,0,0,16,16,16.0f,{0.5f,0.5f},false,false,false},
        {1,1,1,1},42,0,2,3};
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    root = henka_scene_create_entity(scene);
    child = henka_scene_create_entity(scene);
    HENKA_TEST_ASSERT(root != HENKA_INVALID_ENTITY && child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene,child,root,
        HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_sprite2d(scene,child,&sprite) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(scene,root,&prefab) == HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(prefab == NULL);
    HENKA_TEST_ASSERT(henka_scene_set_entity_sprite2d(scene,child,NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction_proxy_parent(scene,child,root)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(scene,child,&prefab)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(prefab==NULL);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(scene,root,&prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(prefab != NULL);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(scene);
}

static void henka_test_prefab_interaction_links(void)
{
    henka_scene* scene = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_prefab_instance* copy = NULL;
    henka_entity mapped, owner, copy_child, copy_owner, actual;
    henka_prefab_source_id child_id;
    size_t index;
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    const henka_entity child = henka_scene_create_entity(scene);
    const henka_entity root = henka_scene_create_entity(scene);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene, child, root,
        HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction_proxy_parent(scene, child, root) == HENKA_SUCCESS);
    const henka_bounds bounds={{0,0,0},{0.25f,0.25f,0.25f}};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene,child,bounds)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction(scene,root,
        &(henka_interaction_desc){true,6,"Inspect assembly"})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(scene, root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, child, &index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(prefab,index,&child_id)==HENKA_SUCCESS);
    henka_transform position=henka_transform_identity();
    position.position.z=3;
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(prefab, scene,
        position, &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(instance, index, &mapped) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(instance, &owner) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction_proxy_parent(scene, mapped, &actual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual == owner && owner != root);
    const henka_ray ray={{0,0,1},{0,0,1}};
    HENKA_TEST_ASSERT(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,
        ray.origin,&actual)==HENKA_INTERACTION_RESULT_UNAVAILABLE && actual==HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_can_interact(scene,owner,ray.origin)==HENKA_INTERACTION_RESULT_AVAILABLE);
    HENKA_TEST_ASSERT(henka_prefab_instance_duplicate(instance, &copy) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(copy, index, &copy_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(copy, &copy_owner) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction_proxy_parent(scene, copy_child, &actual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual == copy_owner && actual != owner && actual != root);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction_proxy_parent(scene, child, HENKA_INVALID_ENTITY) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(prefab, scene, root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction_proxy_parent(scene, mapped, &actual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction_proxy_parent(scene, copy_child, &actual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual == copy_owner);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction_proxy_parent(scene, child, root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(prefab, scene, root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction_proxy_parent(scene, mapped, &actual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual == owner);
    const henka_entity new_parent=henka_scene_create_entity(scene);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene,new_parent,root,HENKA_SCENE_PARENT_KEEP_LOCAL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction_proxy_parent(scene,child,HENKA_INVALID_ENTITY)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene,child,new_parent,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction_proxy_parent(scene,child,new_parent)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(prefab,scene,root)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(instance,child_id,&actual)==HENKA_SUCCESS && actual==mapped);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction_proxy_parent(scene,mapped,&actual)==HENKA_SUCCESS && actual!=owner);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(scene,mapped,&owner)==HENKA_SUCCESS && actual==owner);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(copy)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction_proxy_parent(scene,child,HENKA_INVALID_ENTITY)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene,child,root,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction_proxy_parent(scene,child,root)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(prefab,scene,root)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(instance,&owner)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction_proxy_parent(scene,mapped,&actual)==HENKA_SUCCESS && actual==owner);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(scene,mapped,&actual)==HENKA_SUCCESS && actual==owner);
    henka_prefab_instance* const instances[]={instance,copy};
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh_batch(instances,2U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(copy,child_id,&actual)==HENKA_SUCCESS && actual==copy_child);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction_proxy_parent(scene,copy_child,&actual)==HENKA_SUCCESS && actual==copy_owner);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(scene,copy_child,&actual)==HENKA_SUCCESS && actual==copy_owner);
    henka_prefab_instance_destroy(copy);
    henka_prefab_instance_destroy(instance);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(scene);
}

static void henka_test_scene_capacity_growth(void)
{
    enum
    {
        ENTITY_COUNT = 40
    };
    henka_entity entities[ENTITY_COUNT];
    henka_entity replacement;
    henka_scene* scene;
    henka_transform replacement_transform;
    int index;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) != 0U);
    for (index = 0; index < ENTITY_COUNT; ++index)
    {
        entities[index] = henka_scene_create_entity(scene);
        HENKA_TEST_ASSERT(entities[index] != HENKA_INVALID_ENTITY);
    }

    {
        const uint64_t initial_revision = henka_scene_get_render_revision(scene);
        henka_transform changed_transform = henka_transform_identity();
        changed_transform.position.x = 1.0f;
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
            scene,
            entities[0],
            changed_transform) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) > initial_revision);
    }

    HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene) == (size_t)ENTITY_COUNT);
    henka_scene_destroy_entity(scene, entities[7]);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene) == (size_t)ENTITY_COUNT - 1U);

    replacement = henka_scene_create_entity_named(scene, "Replacement");
    HENKA_TEST_ASSERT(replacement != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(replacement != entities[7]);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_valid(scene, entities[7]));
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(scene, replacement));
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene) == (size_t)ENTITY_COUNT);
    HENKA_TEST_ASSERT(
        henka_scene_get_entity_at_storage_index(scene, 7U) == replacement);
    HENKA_TEST_ASSERT(
        henka_scene_get_entity_at_storage_index(scene, 0U) == entities[0]);
    HENKA_TEST_ASSERT(
        henka_scene_get_entity_at_storage_index(scene, ENTITY_COUNT) == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(strcmp(henka_scene_get_entity_name(scene, replacement), "Replacement") == 0);

    replacement_transform = henka_transform_identity();
    replacement_transform.position.x = 8.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene,
        replacement,
        replacement_transform) == HENKA_SUCCESS);
    replacement_transform.position.x = -12.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene,
        entities[7],
        replacement_transform) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
        scene,
        replacement,
        &replacement_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        replacement_transform.position.x,
        8.0f,
        0.0001f);

    henka_scene_destroy(scene);
}

static void henka_test_scene_revision_exhaustion(void)
{
    henka_scene* scene;
    henka_entity entity;
    henka_entity rejected_entity;
    henka_camera camera;
    henka_material material;
    henka_transform before;
    henka_transform attempted;
    const float previous_light_intensity = 3.0f;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Revision Exhaustion");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
        scene, entity, &before) == HENKA_SUCCESS);

    scene->render_revision = UINT64_MAX;
    scene->content_revision = UINT64_MAX;
    attempted = before;
    attempted.position.x = 4.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene, entity, attempted) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
        scene, entity, &attempted) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        attempted.position.x, before.position.x, 0.0001f);
    HENKA_TEST_ASSERT(scene->render_revision == UINT64_MAX);
    HENKA_TEST_ASSERT(scene->content_revision == UINT64_MAX);

    material = henka_material_default();
    material.shader = (henka_shader*)(uintptr_t)1U;
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(
        scene, entity, material) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction(
        scene,
        entity,
        &(henka_interaction_desc){true, 5.0f, "Interact"}) == HENKA_ERROR_LIMIT);

    rejected_entity = henka_scene_create_entity_named(scene, "Rejected");
    HENKA_TEST_ASSERT(rejected_entity == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene) == 1U);
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 1.0f, 0.1f, 100.0f);
    HENKA_TEST_ASSERT(henka_scene_set_camera(scene, &camera) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(!scene->has_camera);
    henka_scene_set_light_intensity(scene, 7.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene->light_intensity, previous_light_intensity, 0.0001f);

    henka_scene_destroy(scene);
}

static void henka_test_scene_extended_lights(void)
{
    henka_scene* scene=NULL;henka_scene* clone=NULL;
    henka_scene_light_desc light={HENKA_SCENE_LIGHT_POINT,{0,1,0},{0,-1,0},{1,.8f,.6f},1,10,1,.5f,true, {0}},out={0};
    henka_scene_render_resources legacy;
    const henka_scene_light_entry* entries=NULL;
    size_t count=0;uint32_t id=UINT32_MAX;
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    for(uint32_t i=0;i<12;++i){light.position.x=(float)i;light.enabled=i!=11;
        HENKA_TEST_ASSERT(henka_scene_add_light(scene,light,&id)==HENKA_SUCCESS&&id==i);}
    HENKA_TEST_ASSERT(henka_scene_get_light_count(scene)==12);
    HENKA_TEST_ASSERT(henka_scene_remove_light(scene,7)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_add_light(scene,light,&id)==HENKA_SUCCESS&&id==7);
    HENKA_TEST_ASSERT(henka_scene_get_light(scene,11,&out)==HENKA_SUCCESS&&!out.enabled);
    HENKA_TEST_ASSERT(henka_scene_get_render_resources(scene,&legacy)==HENKA_SUCCESS);
    legacy.local_lights[0].intensity=2;
    HENKA_TEST_ASSERT(henka_scene_set_render_resources(scene,legacy)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_light_count(scene)==12);
    HENKA_TEST_ASSERT(henka_scene_get_extended_lights(scene,&entries,&count)==HENKA_SUCCESS&&count==8);
    uint64_t revision=henka_scene_get_render_revision(scene);
    HENKA_TEST_ASSERT(henka_scene_set_extended_lights(scene,entries,count)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene)==revision);
    henka_memory_test_fail_after(0);
    {henka_result r=henka_scene_add_light(scene,light,&id);henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(r==HENKA_ERROR_OUT_OF_MEMORY&&id==UINT32_MAX);}
    HENKA_TEST_ASSERT(henka_scene_get_light_count(scene)==12&&henka_scene_get_render_revision(scene)==revision);
    henka_memory_test_fail_after(1);
    {henka_result r=henka_scene_clone(scene,&clone);henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(r==HENKA_ERROR_OUT_OF_MEMORY&&clone==NULL);}
    HENKA_TEST_ASSERT(henka_scene_clone(scene,&clone)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_remove_light(clone,5)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_light(scene,5,&out)==HENKA_SUCCESS&&out.position.x==5);
    HENKA_TEST_ASSERT(henka_scene_get_light_count(clone)==11&&henka_scene_get_light_count(scene)==12);
    henka_scene_light_entry invalid[2]={{4,light},{4,light}};
    HENKA_TEST_ASSERT(henka_scene_set_extended_lights(scene,invalid,2)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_light_count(scene)==12&&henka_scene_get_render_revision(scene)==revision);
    henka_scene_destroy(clone);henka_scene_destroy(scene);
}

static void henka_test_scene_deep_hierarchy(void)
{
    henka_scene* scene;
    henka_scene* clone;
    henka_entity root;
    henka_entity leaf;
    henka_transform transform = henka_transform_identity();
    henka_transform observed;
    uint64_t revision;
    size_t index;
    const size_t depth = 600U;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    root = henka_scene_create_entity_named(scene, "Deep root");
    HENKA_TEST_ASSERT(root != HENKA_INVALID_ENTITY);
    leaf = root;
    transform.position.x = 1.0f;
    for (index = 1U; index < depth; ++index)
    {
        const henka_entity child = henka_scene_create_entity_named(scene, "Deep child");
        HENKA_TEST_ASSERT(child != HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
            scene, child, transform) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
            scene, child, leaf, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
        leaf = child;
    }
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, leaf, &observed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(observed.position.x, 599.0f, 0.0001f);
    revision = henka_scene_get_render_revision(scene);
    transform.position.x = 2.0f;
    henka_memory_test_fail_after(0U);
    {
        const henka_result result = henka_scene_set_entity_transform(scene, root, transform);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(result == HENKA_ERROR_OUT_OF_MEMORY);
    }
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, leaf, &observed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(observed.position.x, 599.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, root, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, leaf, &observed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(observed.position.x, 601.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, root, leaf, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_clone(scene, &clone) == HENKA_SUCCESS);
    transform.position.x = 3.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(clone, root, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(clone, leaf, &observed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(observed.position.x, 602.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, leaf, &observed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(observed.position.x, 601.0f, 0.0001f);
    henka_scene_destroy(clone);
    henka_scene_destroy(scene);
}

static void henka_test_scene_hierarchy(void)
{
    henka_scene* scene;
    henka_scene* clone;
    henka_entity root;
    henka_entity child;
    henka_entity grandchild;
    henka_entity alternate_root;
    henka_entity nonuniform_root;
    henka_entity parent;
    henka_transform transform;
    henka_transform world_before;
    henka_transform child_world_before_destroy;
    henka_transform local;
    henka_transform expected_world;
    henka_bounds child_local_bounds;
    henka_bounds child_world_bounds;
    henka_quat normalized_rotation;
    uint64_t revision_before;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    root = henka_scene_create_entity_named(scene, "Hierarchy Root");
    child = henka_scene_create_entity_named(scene, "Hierarchy Child");
    grandchild = henka_scene_create_entity_named(scene, "Hierarchy Grandchild");
    alternate_root = henka_scene_create_entity_named(scene, "Alternate Root");
    nonuniform_root = henka_scene_create_entity_named(scene, "Nonuniform Root");
    HENKA_TEST_ASSERT(root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(grandchild != HENKA_INVALID_ENTITY);

    transform = henka_transform_identity();
    transform.position = (henka_vec3){10.0f, 2.0f, -3.0f};
    transform.scale = (henka_vec3){2.0f, 2.0f, 2.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, root, transform) == HENKA_SUCCESS);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){1.0f, 2.0f, 3.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(scene, child, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, child, root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(scene, child, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, child, &world_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.position.x, 12.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.position.y, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.position.z, 3.0f, 0.0001f);
    child_local_bounds = (henka_bounds){{0.0f, 0.0f, 0.0f}, {1.0f, 2.0f, 3.0f}};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(
        scene, child, child_local_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_bounds(
        scene, child, &child_world_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.center.x, 12.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.center.y, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.center.z, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.extents.x, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.extents.y, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.extents.z, 6.0f, 0.0001f);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){20.0f, 2.0f, -3.0f};
    transform.scale = (henka_vec3){2.0f, 2.0f, 2.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, root, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_bounds(
        scene, child, &child_world_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.center.x, 22.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.center.y, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.center.z, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(
        scene, child, &world_before) == HENKA_SUCCESS);
    revision_before = henka_scene_get_render_revision(scene);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene, child, world_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision_before);

    transform = henka_transform_identity();
    transform.position = (henka_vec3){1.0f, 2.0f, 3.0f};
    transform.rotation = henka_quat_from_axis_angle(
        (henka_vec3){0.0f, 1.0f, 0.0f}, 45.0f * HENKA_DEG_TO_RAD);
    transform.rotation.x *= 2.0f;
    transform.rotation.y *= 2.0f;
    transform.rotation.z *= 2.0f;
    transform.rotation.w *= 2.0f;
    normalized_rotation = henka_quat_normalize(transform.rotation);
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(scene, child, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, child, &world_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.rotation.y, normalized_rotation.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.rotation.w, normalized_rotation.w, 0.0001f);
    revision_before = henka_scene_get_render_revision(scene);
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
        scene, child, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision_before);

    transform = henka_transform_identity();
    transform.position = (henka_vec3){10.0f, 2.0f, -3.0f};
    transform.rotation = henka_quat_from_axis_angle(
        (henka_vec3){0.0f, 1.0f, 0.0f}, 90.0f * HENKA_DEG_TO_RAD);
    transform.scale = (henka_vec3){2.0f, 2.0f, 2.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, root, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, child, &world_before) == HENKA_SUCCESS);
    expected_world = henka_transform_identity();
    expected_world.position = henka_vec3_add(
        transform.position,
        henka_quat_rotate_vec3(
            transform.rotation,
            (henka_vec3){2.0f, 4.0f, 6.0f}));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.position.x, expected_world.position.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.position.y, expected_world.position.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.position.z, expected_world.position.z, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_bounds(
        scene, child, &child_world_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.center.x, expected_world.position.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.center.y, expected_world.position.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.center.z, expected_world.position.z, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.extents.x, 5.656854f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.extents.y, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(child_world_bounds.extents.z, 5.656854f, 0.0001f);

    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, grandchild, child, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, root, grandchild, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(scene, root, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == HENKA_INVALID_ENTITY);

    transform = henka_transform_identity();
    transform.position = (henka_vec3){-5.0f, 0.0f, 4.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, alternate_root, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, child, alternate_root, HENKA_SCENE_PARENT_KEEP_WORLD) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, child, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, world_before.position.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.y, world_before.position.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.z, world_before.position.z, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(scene, child, &local) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        local.position.x,
        world_before.position.x - (-5.0f),
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        local.position.y,
        world_before.position.y,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        local.position.z,
        world_before.position.z - 4.0f,
        0.0001f);
    revision_before = henka_scene_get_render_revision(scene);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, child, alternate_root, HENKA_SCENE_PARENT_KEEP_WORLD) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision_before);

    transform = henka_transform_identity();
    transform.position = (henka_vec3){-7.0f, 1.0f, 4.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, child, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, child, &world_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.position.x, -7.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.position.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_before.position.z, 4.0f, 0.0001f);

    transform = henka_transform_identity();
    transform.scale = (henka_vec3){2.0f, 1.0f, 2.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, nonuniform_root, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, grandchild, nonuniform_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, child, HENKA_INVALID_ENTITY, HENKA_SCENE_PARENT_KEEP_WORLD) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(scene, child, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, child, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, -7.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, child, HENKA_INVALID_ENTITY, (henka_scene_parenting_mode)99) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, child, (henka_entity)0x1234U, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(scene, HENKA_INVALID_ENTITY, &parent) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, child, alternate_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, child, &world_before) == HENKA_SUCCESS);
    clone = NULL;
    HENKA_TEST_ASSERT(henka_scene_clone(scene, &clone) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(clone, child, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == alternate_root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(clone, child, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, world_before.position.x, 0.0001f);
    henka_scene_destroy(clone);

    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(
        scene, child, &child_world_before_destroy) == HENKA_SUCCESS);
    henka_scene_destroy_entity(scene, alternate_root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(scene, child, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(scene, child, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, child_world_before_destroy.position.x, 0.0001f);
    henka_scene_destroy(scene);
}

static void henka_test_prefab_snapshot_and_transaction(void)
{
    henka_scene* source;
    henka_scene* target;
    henka_prefab* prefab;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity source_visual;
    henka_entity source_external_owner;
    henka_entity source_external_visual;
    henka_entity instance_root;
    henka_entity instance_child;
    henka_entity instance_visual;
    henka_entity instance_external_visual;
    henka_entity holder;
    henka_entity stale_holder;
    henka_entity nested_root;
    henka_entity nested_child;
    henka_entity parent;
    henka_entity selection_owner;
    size_t target_count;
    henka_transform transform;
    henka_bounds bounds;
    henka_interaction_desc interaction;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_child = henka_scene_create_entity_named(source, "Prefab Child");
    source_root = henka_scene_create_entity_named(source, "Prefab Root");
    source_visual = henka_scene_create_entity_named(source, "Prefab Visual");
    source_external_owner = henka_scene_create_entity_named(source, "External Owner");
    source_external_visual = henka_scene_create_entity_named(source, "Prefab External Visual");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_visual != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_external_owner != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_external_visual != HENKA_INVALID_ENTITY);

    transform = henka_transform_identity();
    transform.position = (henka_vec3){10.0f, 2.0f, -4.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(source, source_root, transform) == HENKA_SUCCESS);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){2.0f, 3.0f, 4.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(source, source_child, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_tag(source, source_child, "prefab-part") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(source, source_child, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_renderer_enabled(source, source_child, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_flags(
        source, source_child, HENKA_SCENE_ENTITY_FLAG_HELPER) == HENKA_SUCCESS);
    bounds = (henka_bounds){{-1.0f, -2.0f, -3.0f}, {1.0f, 2.0f, 3.0f}};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(source, source_child, bounds) == HENKA_SUCCESS);
    interaction = (henka_interaction_desc){true, 6.0f, "Inspect prefab part"};
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction(source, source_child, &interaction) == HENKA_SUCCESS);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){-3.0f, 1.0f, 2.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(source, source_visual, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_visual, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(
        source, source_visual, source_root) == HENKA_SUCCESS);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){4.0f, -1.0f, -2.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(source, source_external_visual, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_external_visual, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(
        source, source_external_visual, source_external_owner) == HENKA_SUCCESS);

    prefab = NULL;
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_entity_count(prefab) == 4U);
    henka_scene_destroy(source);

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){30.0f, 5.0f, 7.0f};
    transform.scale.x = 0.0f;
    HENKA_TEST_ASSERT(henka_prefab_instantiate(prefab, target, transform, &instance_root) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == 0U);

    transform = henka_transform_identity();
    transform.position = (henka_vec3){30.0f, 5.0f, 7.0f};
    HENKA_TEST_ASSERT(henka_prefab_instantiate(prefab, target, transform, &instance_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == 4U);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_name(
        target, "Prefab Child", &instance_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_scene_get_entity_name(target, instance_root), "Prefab Root") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_scene_get_entity_name(target, instance_child), "Prefab Child") == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(target, instance_child, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == instance_root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(target, instance_child, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, 32.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.y, 8.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.z, 11.0f, 0.0001f);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_visible(target, instance_child));
    HENKA_TEST_ASSERT(!henka_scene_is_entity_renderer_enabled(target, instance_child));
    HENKA_TEST_ASSERT(henka_scene_is_entity_helper(target, instance_child));
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(target, instance_child, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.extents.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction(target, instance_child, &interaction) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(interaction.enabled && strcmp(interaction.prompt, "Inspect prefab part") == 0);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_name(
        target, "Prefab Visual", &instance_visual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(target, instance_visual, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == instance_root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(
        target, instance_visual, &selection_owner) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selection_owner == instance_root);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_name(
        target, "Prefab External Visual", &instance_external_visual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(
        target, instance_external_visual, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == instance_root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(
        target, instance_external_visual, &selection_owner) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selection_owner == instance_external_visual);

    holder = henka_scene_create_entity_named(target, "Prefab Holder");
    HENKA_TEST_ASSERT(holder != HENKA_INVALID_ENTITY);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){100.0f, 10.0f, -20.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(target, holder, transform) == HENKA_SUCCESS);
    nested_root = HENKA_INVALID_ENTITY;
    target_count = henka_scene_get_entity_count(target);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_under_parent(
        prefab,
        target,
        HENKA_INVALID_ENTITY,
        henka_transform_identity(),
        &nested_root) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(nested_root == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == target_count);
    stale_holder = holder;
    henka_scene_destroy_entity(target, stale_holder);
    target_count = henka_scene_get_entity_count(target);
    nested_root = HENKA_INVALID_ENTITY;
    HENKA_TEST_ASSERT(henka_prefab_instantiate_under_parent(
        prefab,
        target,
        stale_holder,
        henka_transform_identity(),
        &nested_root) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(nested_root == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == target_count);

    holder = henka_scene_create_entity_named(target, "Prefab Holder Reused");
    HENKA_TEST_ASSERT(holder != HENKA_INVALID_ENTITY);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){100.0f, 10.0f, -20.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(target, holder, transform) == HENKA_SUCCESS);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){1.0f, 2.0f, 3.0f};
    HENKA_TEST_ASSERT(henka_prefab_instantiate_under_parent(
        prefab, target, holder, transform, &nested_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(nested_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(target, nested_root, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == holder);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(target, nested_root, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, 101.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.y, 12.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.z, -17.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(target, nested_root, &target_count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(target_count == 3U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_at_index(
        target, nested_root, 0U, &nested_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(target, nested_child, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == nested_root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(target, nested_child, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, 103.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.y, 15.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.z, -13.0f, 0.0001f);

    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
}

static void henka_test_presentation_update_compatibility(void)
{
    henka_scene* scene = NULL;
    henka_entity entity;
    henka_scene_entity_presentation_update legacy_update;
    henka_material material = henka_material_default();

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Presentation Compatibility");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_renderer_enabled(scene, entity, false) == HENKA_SUCCESS);
    legacy_update = (henka_scene_entity_presentation_update){
        .name="Presentation Compatibility Updated",
        .transform=henka_transform_identity(),
        .visible=true,
        .interaction={false, 0.0f, NULL},
        .apply_material=false,
        .material=material};
    HENKA_TEST_ASSERT(henka_scene_apply_entity_presentation(
        scene, entity, &legacy_update) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(
        henka_scene_get_entity_name(scene, entity),
        "Presentation Compatibility Updated") == 0);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_renderer_enabled(scene, entity));
    henka_scene_destroy(scene);
}

static void henka_test_prefab_instance_mapping(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity source_outside;
    henka_entity instance_root = HENKA_INVALID_ENTITY;
    henka_entity instance_child = HENKA_INVALID_ENTITY;
    henka_entity parent;
    henka_entity mapping_parent = HENKA_INVALID_ENTITY;
    henka_entity stale_mapping_parent = HENKA_INVALID_ENTITY;
    size_t root_index = SIZE_MAX;
    size_t child_index = SIZE_MAX;
    size_t outside_index = SIZE_MAX;
    size_t count;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Mapped Root");
    source_child = henka_scene_create_entity_named(source, "Mapped Child");
    source_outside = henka_scene_create_entity_named(source, "Unmapped Source");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_outside != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(
        prefab, source_root, &root_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(
        prefab, source_child, &child_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(root_index != child_index);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(
        prefab, source_outside, &outside_index) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(outside_index == SIZE_MAX);
    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab,
        target,
        henka_transform_identity(),
        &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance != NULL);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &instance_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_count(instance) == 2U);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(
        instance, root_index, &instance_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(
        instance, child_index, &instance_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(
        target, instance_child, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == instance_root);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(
        instance, 2U, &instance_child) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(instance_child == HENKA_INVALID_ENTITY);

    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(
        instance, child_index, &instance_child) == HENKA_SUCCESS);
    henka_scene_destroy_entity(target, instance_child);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(
        instance, child_index, &instance_child) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(instance_child == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == 1U);
    count = henka_scene_get_entity_count(target);
    henka_prefab_instance_destroy(instance);
    instance = NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == count);

    mapping_parent = henka_scene_create_entity_named(target, "Mapped Parent");
    HENKA_TEST_ASSERT(mapping_parent != HENKA_INVALID_ENTITY);
    count = henka_scene_get_entity_count(target);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_under_parent_with_instance(
        prefab,
        target,
        HENKA_INVALID_ENTITY,
        henka_transform_identity(),
        &instance) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(instance == NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == count);
    stale_mapping_parent = mapping_parent;
    henka_scene_destroy_entity(target, stale_mapping_parent);
    count = henka_scene_get_entity_count(target);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_under_parent_with_instance(
        prefab,
        target,
        stale_mapping_parent,
        henka_transform_identity(),
        &instance) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(instance == NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == count);

    mapping_parent = henka_scene_create_entity_named(target, "Mapped Parent Reused");
    HENKA_TEST_ASSERT(mapping_parent != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_under_parent_with_instance(
        prefab,
        target,
        mapping_parent,
        henka_transform_identity(),
        &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance != NULL);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_count(instance) == 2U);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &instance_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(
        instance, child_index, &instance_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(
        target, instance_child, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == instance_root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(
        target, instance_root, &parent) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(parent == mapping_parent);
    count = henka_scene_get_entity_count(target);
    henka_prefab_instance_destroy(instance);
    instance = NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == count);

    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
}

static void henka_test_prefab_instance_destroy_entities(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_scene* capacity_target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_prefab_instance* capacity_instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    size_t index;
    size_t target_count;
    uint64_t render_revision;
    uint64_t content_revision;
    henka_entity mapped_entity;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Destroy Root");
    source_child = henka_scene_create_entity_named(source, "Destroy Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, target, henka_transform_identity(), &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance != NULL);
    target_count = henka_scene_get_entity_count(target);
    render_revision = henka_scene_get_render_revision(target);
    content_revision = target->content_revision;
    HENKA_TEST_ASSERT(target_count == 2U);

    HENKA_TEST_ASSERT(
        henka_prefab_instance_destroy_entities(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == 0U);
    HENKA_TEST_ASSERT(
        henka_scene_get_render_revision(target) == render_revision + 2U);
    HENKA_TEST_ASSERT(target->content_revision == content_revision + 2U);
    for (index = 0U;
        index < henka_prefab_instance_get_entity_count(instance);
        ++index)
    {
        mapped_entity = HENKA_INVALID_ENTITY;
        HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(
            instance, index, &mapped_entity) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(mapped_entity == HENKA_INVALID_ENTITY);
    }
    mapped_entity = HENKA_INVALID_ENTITY;
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &mapped_entity) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(mapped_entity == HENKA_INVALID_ENTITY);

    render_revision = henka_scene_get_render_revision(target);
    content_revision = target->content_revision;
    HENKA_TEST_ASSERT(
        henka_prefab_instance_destroy_entities(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == 0U);
    HENKA_TEST_ASSERT(
        henka_scene_get_render_revision(target) == render_revision);
    HENKA_TEST_ASSERT(target->content_revision == content_revision);
    henka_prefab_instance_destroy(instance);
    instance = NULL;
    henka_scene_destroy(target);
    target = NULL;

    HENKA_TEST_ASSERT(henka_scene_create(&capacity_target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab,
        capacity_target,
        henka_transform_identity(),
        &capacity_instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(capacity_instance != NULL);
    target_count = henka_scene_get_entity_count(capacity_target);
    render_revision = UINT64_MAX - UINT64_C(1);
    content_revision = UINT64_MAX - UINT64_C(1);
    capacity_target->render_revision = render_revision;
    capacity_target->content_revision = content_revision;
    HENKA_TEST_ASSERT(
        henka_prefab_instance_destroy_entities(capacity_instance) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(capacity_target) == target_count);
    HENKA_TEST_ASSERT(
        henka_scene_get_render_revision(capacity_target) == render_revision);
    HENKA_TEST_ASSERT(capacity_target->content_revision == content_revision);
    mapped_entity = HENKA_INVALID_ENTITY;
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        capacity_instance, &mapped_entity) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(mapped_entity != HENKA_INVALID_ENTITY);
    henka_prefab_instance_destroy(capacity_instance);
    henka_scene_destroy(capacity_target);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(source);
}

static void henka_test_prefab_revision_refresh(void)
{
    henka_scene* source = NULL;
    henka_scene* target_before = NULL;
    henka_scene* target_after = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* old_instance = NULL;
    henka_prefab_instance* new_instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity stale_root;
    henka_entity old_root = HENKA_INVALID_ENTITY;
    henka_entity new_root = HENKA_INVALID_ENTITY;
    henka_entity found = HENKA_INVALID_ENTITY;
    size_t snapshot_count;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Refresh Root");
    source_child = henka_scene_create_entity_named(source, "Refresh Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(prefab) == 1U);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, NULL, henka_transform_identity(), &old_instance) ==
        HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(old_instance == NULL);
    HENKA_TEST_ASSERT(henka_scene_create(&target_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, target_before, henka_transform_identity(), &old_instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_prefab_revision(old_instance) == 1U);

    HENKA_TEST_ASSERT(henka_scene_set_entity_name(
        source, source_child, "Refresh Child Updated") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(prefab) == 2U);
    HENKA_TEST_ASSERT(henka_prefab_get_entity_count(prefab) == 2U);

    HENKA_TEST_ASSERT(henka_scene_create(&target_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, target_after, henka_transform_identity(), &new_instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_prefab_revision(new_instance) == 2U);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(new_instance, &new_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_name(
        target_after, "Refresh Child Updated", &found) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found != HENKA_INVALID_ENTITY);

    stale_root = source_root;
    henka_scene_destroy_entity(source, stale_root);
    snapshot_count = henka_prefab_get_entity_count(prefab);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, stale_root) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(prefab) == 2U);
    HENKA_TEST_ASSERT(henka_prefab_get_entity_count(prefab) == snapshot_count);
    HENKA_TEST_ASSERT(henka_prefab_instantiate(
        prefab, target_after, henka_transform_identity(), &old_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(old_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_name(
        target_after, "Refresh Child Updated", &found) == HENKA_SUCCESS);

    henka_prefab_instance_destroy(old_instance);
    henka_prefab_instance_destroy(new_instance);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target_before);
    henka_scene_destroy(target_after);
    henka_scene_destroy(source);
}

static void henka_test_prefab_source_local_identity(void)
{
    henka_scene* source = NULL;
    henka_prefab* prefab = NULL;
    henka_entity root;
    henka_entity first_child;
    henka_entity second_child;
    henka_prefab_source_id root_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_prefab_source_id first_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_prefab_source_id second_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    size_t root_index = SIZE_MAX;
    size_t first_index = SIZE_MAX;
    size_t second_index = SIZE_MAX;
    size_t found_index = SIZE_MAX;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    root = henka_scene_create_entity_named(source, "Source Identity Root");
    first_child = henka_scene_create_entity_named(source, "Source Identity First");
    HENKA_TEST_ASSERT(root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(first_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, first_child, root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(source, root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, root, &root_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, first_child, &first_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(prefab, root_index, &root_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(prefab, first_index, &first_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(root_source_id != HENKA_INVALID_PREFAB_SOURCE_ID);
    HENKA_TEST_ASSERT(first_source_id != HENKA_INVALID_PREFAB_SOURCE_ID);
    HENKA_TEST_ASSERT(root_source_id != first_source_id);
    HENKA_TEST_ASSERT(henka_prefab_find_source_id(
        prefab, first_source_id, &found_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found_index == first_index);
    found_index = SIZE_MAX;
    HENKA_TEST_ASSERT(henka_prefab_find_source_id(
        prefab, HENKA_INVALID_PREFAB_SOURCE_ID, &found_index) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(found_index == SIZE_MAX);
    second_source_id = UINT64_C(99);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        prefab, SIZE_MAX, &second_source_id) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(second_source_id == HENKA_INVALID_PREFAB_SOURCE_ID);

    HENKA_TEST_ASSERT(henka_scene_set_entity_name(
        source, first_child, "Source Identity First Updated") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(prefab, source, root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, root, &found_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(prefab, found_index, &second_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(second_source_id == root_source_id);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, first_child, &found_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(prefab, found_index, &second_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(second_source_id == first_source_id);

    second_child = henka_scene_create_entity_named(source, "Source Identity Second");
    HENKA_TEST_ASSERT(second_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, second_child, root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(prefab, source, root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, second_child, &second_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(prefab, second_index, &second_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(second_source_id > first_source_id);
    HENKA_TEST_ASSERT(henka_prefab_find_source_id(
        prefab, second_source_id, &found_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found_index == second_index);

    henka_prefab_destroy(prefab);
    henka_scene_destroy(source);
}

static void henka_test_prefab_instance_source_mapping(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* first_instance = NULL;
    henka_prefab_instance* second_instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity first_root = HENKA_INVALID_ENTITY;
    henka_entity first_child = HENKA_INVALID_ENTITY;
    henka_entity second_root = HENKA_INVALID_ENTITY;
    henka_entity second_child = HENKA_INVALID_ENTITY;
    henka_prefab_source_id root_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_prefab_source_id child_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Mapped Source Root");
    source_child = henka_scene_create_entity_named(source, "Mapped Source Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(prefab, 0U, &root_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(prefab, 1U, &child_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(root_source_id != child_source_id);

    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, target, henka_transform_identity(), &first_instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, target, henka_transform_identity(), &second_instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(first_instance != NULL);
    HENKA_TEST_ASSERT(second_instance != NULL);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        first_instance, root_source_id, &first_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        first_instance, child_source_id, &first_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        second_instance, root_source_id, &second_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        second_instance, child_source_id, &second_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(first_root != second_root);
    HENKA_TEST_ASSERT(first_child != second_child);
    HENKA_TEST_ASSERT(first_root != first_child);
    HENKA_TEST_ASSERT(second_root != second_child);
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(target, first_child, &first_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(first_root != HENKA_INVALID_ENTITY);

    henka_scene_destroy_entity(target, second_child);
    second_child = HENKA_INVALID_ENTITY;
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        second_instance, child_source_id, &second_child) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(second_child == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        first_instance, HENKA_INVALID_PREFAB_SOURCE_ID, &second_child) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(second_child == HENKA_INVALID_ENTITY);

    henka_prefab_instance_destroy(first_instance);
    henka_prefab_instance_destroy(second_instance);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
}

static void henka_test_prefab_instance_transform_overrides(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity instance_child = HENKA_INVALID_ENTITY;
    henka_prefab_source_id child_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_transform source_child_transform = henka_transform_identity();
    henka_transform override_transform = henka_transform_identity();
    henka_transform current_transform = henka_transform_identity();
    henka_transform expected_transform = henka_transform_identity();
    uint64_t render_revision;
    bool has_override = true;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Override Source Root");
    source_child = henka_scene_create_entity_named(source, "Override Source Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    source_child_transform.position = (henka_vec3){1.0f, 2.0f, 3.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
        source, source_child, source_child_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        prefab, 1U, &child_source_id) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, target, henka_transform_identity(), &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance != NULL);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        instance, child_source_id, &instance_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance_child != HENKA_INVALID_ENTITY);

    HENKA_TEST_ASSERT(henka_prefab_instance_get_local_transform_override(
        instance, child_source_id, &has_override, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!has_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 3.0f, 0.0001f);

    override_transform.position = (henka_vec3){5.0f, 6.0f, 7.0f};
    override_transform.rotation = (henka_quat){0.0f, 0.0f, 0.0f, 2.0f};
    render_revision = henka_scene_get_render_revision(target);
    HENKA_TEST_ASSERT(henka_prefab_instance_set_local_transform_override(
        instance, child_source_id, override_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) == render_revision + 1U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        target, instance_child, &expected_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(expected_transform.position.x, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(expected_transform.position.y, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(expected_transform.position.z, 7.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(expected_transform.rotation.w, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_local_transform_override(
        instance, child_source_id, &has_override, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(has_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 7.0f, 0.0001f);

    render_revision = henka_scene_get_render_revision(target);
    HENKA_TEST_ASSERT(henka_prefab_instance_set_local_transform_override(
        instance, child_source_id, expected_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) == render_revision);

    render_revision = henka_scene_get_render_revision(target);
    HENKA_TEST_ASSERT(henka_prefab_instance_clear_local_transform_override(
        instance, child_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) == render_revision + 1U);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_local_transform_override(
        instance, child_source_id, &has_override, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!has_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 3.0f, 0.0001f);

    render_revision = henka_scene_get_render_revision(target);
    HENKA_TEST_ASSERT(henka_prefab_instance_clear_local_transform_override(
        instance, child_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) == render_revision);

    henka_scene_destroy_entity(target, instance_child);
    instance_child = HENKA_INVALID_ENTITY;
    has_override = true;
    current_transform.position.x = 42.0f;
    HENKA_TEST_ASSERT(henka_prefab_instance_get_local_transform_override(
        instance, child_source_id, &has_override, &current_transform) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!has_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_prefab_instance_set_local_transform_override(
        instance, child_source_id, override_transform) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_prefab_instance_clear_local_transform_override(
        instance, child_source_id) == HENKA_ERROR_INVALID_ARGUMENT);

    henka_prefab_instance_destroy(instance);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
}

static void henka_test_prefab_instance_refresh_preserves_overrides(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity source_extra;
    henka_entity instance_root = HENKA_INVALID_ENTITY;
    henka_entity instance_child = HENKA_INVALID_ENTITY;
    henka_entity selection_owner = HENKA_INVALID_ENTITY;
    henka_prefab_source_id child_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_transform source_transform = henka_transform_identity();
    henka_transform override_transform = henka_transform_identity();
    henka_transform current_transform = henka_transform_identity();
    henka_bounds source_bounds;
    henka_bounds current_bounds;
    henka_scene_object_info info;
    uint32_t current_flags = HENKA_SCENE_ENTITY_FLAG_NONE;
    bool has_override = false;
    uint64_t prefab_revision;
    uint64_t target_revision;
    uint64_t instance_revision;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Refresh Source Root");
    source_child = henka_scene_create_entity_named(source, "Refresh Source Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    source_transform.position = (henka_vec3){1.0f, 2.0f, 3.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
        source, source_child, source_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        prefab, 1U, &child_source_id) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, target, henka_transform_identity(), &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        instance, child_source_id, &instance_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &instance_root) == HENKA_SUCCESS);

    override_transform.position = (henka_vec3){5.0f, 6.0f, 7.0f};
    HENKA_TEST_ASSERT(henka_prefab_instance_set_local_transform_override(
        instance, child_source_id, override_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_name(
        source, source_child, "Refresh Source Child Updated") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(
        source, source_child, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_tag(
        source, source_child, "refresh-updated-tag") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_flags(
        source,
        source_child,
        HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED) == HENKA_SUCCESS);

    source_bounds = (henka_bounds){
        {2.0f, 3.0f, 4.0f},
        {5.0f, 6.0f, 7.0f}};

    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(
        source, source_child, source_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(
        source, source_child, source_root) == HENKA_SUCCESS);

    source_transform.position = (henka_vec3){9.0f, 10.0f, 11.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
        source, source_child, source_transform) == HENKA_SUCCESS);
    prefab_revision = henka_prefab_get_revision(prefab);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(prefab) == prefab_revision + 1U);

    target_revision = henka_scene_get_render_revision(target);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) > target_revision);
    HENKA_TEST_ASSERT(henka_scene_get_entity_info(
        target, instance_child, &info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(info.name, "Refresh Source Child Updated") == 0);
    HENKA_TEST_ASSERT(!info.visible);

    HENKA_TEST_ASSERT(strcmp(
        henka_scene_get_entity_tag(target, instance_child),
        "refresh-updated-tag") == 0);

    HENKA_TEST_ASSERT(henka_scene_get_entity_flags(
        target,
        instance_child,
        &current_flags) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        current_flags == HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED);

    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        target,
        instance_child,
        &current_bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.center.x,
        source_bounds.center.x,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        current_bounds.extents.z,
        source_bounds.extents.z,
        0.0001f);

    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(
        target,
        instance_child,
        &selection_owner) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selection_owner == instance_root);

    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        target, instance_child, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 7.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_local_transform_override(
        instance, child_source_id, &has_override, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(has_override);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_prefab_revision(instance) ==
        henka_prefab_get_revision(prefab));
    instance_revision = henka_prefab_instance_get_prefab_revision(instance);

    HENKA_TEST_ASSERT(henka_prefab_instance_clear_local_transform_override(
        instance, child_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_prefab_revision(instance)==instance_revision);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        target, instance_child, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 9.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 10.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 11.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_scene_set_entity_tag(
        source, source_child, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(
        source, source_child, source_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_flags(
        source, source_child, HENKA_SCENE_ENTITY_FLAG_NONE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_clear_entity_local_bounds(
        source, source_child) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_prefab_revision(instance)>instance_revision);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_prefab_revision(instance)==henka_prefab_get_revision(prefab));

    HENKA_TEST_ASSERT(
        henka_scene_get_entity_tag(target, instance_child) == NULL);

    HENKA_TEST_ASSERT(henka_scene_get_entity_flags(
        target,
        instance_child,
        &current_flags) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(current_flags == HENKA_SCENE_ENTITY_FLAG_NONE);

    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        target,
        instance_child,
        &current_bounds) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(
        target,
        instance_child,
        &selection_owner) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(selection_owner == instance_child);


    target_revision = henka_scene_get_render_revision(target);
    HENKA_TEST_ASSERT(
        henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_scene_get_render_revision(target) == target_revision);

    source_extra = henka_scene_create_entity_named(
        source, "Refresh Source Extra");
    HENKA_TEST_ASSERT(source_extra != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_extra, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    prefab_revision = henka_prefab_get_revision(prefab);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(prefab) == prefab_revision + 1U);
    target_revision = henka_scene_get_render_revision(target);
    /*
     * Structural source membership is now a supported refresh path.
     * Surviving source identities remain mapped while the added member is
     * materialized into the existing instance.
     */
    HENKA_TEST_ASSERT(
        henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_scene_get_render_revision(target) > target_revision);
    HENKA_TEST_ASSERT(
        henka_prefab_instance_get_entity_count(instance) == 3U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_info(
        target, instance_child, &info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(info.name, "Refresh Source Child Updated") == 0);
    HENKA_TEST_ASSERT(!info.visible);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        target, instance_child, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 9.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 10.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 11.0f, 0.0001f);
    HENKA_TEST_ASSERT(
        henka_prefab_instance_get_prefab_revision(instance) ==
            henka_prefab_get_revision(prefab));

    henka_prefab_instance_destroy(instance);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
}

static void henka_test_prefab_instance_refresh_recovers_scene_edit(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity instance_root = HENKA_INVALID_ENTITY;
    henka_entity instance_child = HENKA_INVALID_ENTITY;
    henka_prefab_source_id child_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_transform source_transform = henka_transform_identity();
    henka_transform root_edit = henka_transform_identity();
    henka_transform scene_edit = henka_transform_identity();
    henka_transform current_transform = henka_transform_identity();
    bool has_override = false;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "External Edit Root");
    source_child = henka_scene_create_entity_named(source, "External Edit Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    source_transform.position = (henka_vec3){1.0f, 2.0f, 3.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
        source, source_child, source_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        prefab, 1U, &child_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, target, henka_transform_identity(), &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        instance, child_source_id, &instance_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &instance_root) == HENKA_SUCCESS);

    root_edit.position = (henka_vec3){20.0f, 21.0f, 22.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
        target, instance_root, root_edit) == HENKA_SUCCESS);
    scene_edit.position = (henka_vec3){5.0f, 6.0f, 7.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
        target, instance_child, scene_edit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_local_transform_override(
        instance,
        child_source_id,
        &has_override,
        &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(has_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 7.0f, 0.0001f);
    source_transform.position = (henka_vec3){9.0f, 10.0f, 11.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
        source, source_child, source_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        target, instance_root, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 20.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 21.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 22.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        target, instance_child, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 7.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_local_transform_override(
        instance, child_source_id, &has_override, &current_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(has_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.x, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.y, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(current_transform.position.z, 7.0f, 0.0001f);

    henka_prefab_instance_destroy(instance);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
}

static void henka_test_prefab_instance_refresh_updates_source_mesh(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_mesh* initial_mesh = NULL;
    henka_mesh* replacement_mesh = NULL;
    henka_mesh* target_mesh = NULL;
    henka_scene_object_info target_info;
    henka_transform authored_override;
    henka_transform read_override;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity source_child = HENKA_INVALID_ENTITY;
    henka_entity instance_child = HENKA_INVALID_ENTITY;
    henka_prefab_source_id child_source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    uint64_t prefab_revision;
    uint64_t instance_prefab_revision;
    bool has_override;
    bool passed = true;

    config.application_name = "Henka Prefab Mesh Refresh Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_mesh_create_cube(engine, &initial_mesh) != HENKA_SUCCESS ||
        henka_mesh_create_cube(engine, &replacement_mesh) != HENKA_SUCCESS ||
        henka_scene_create(&source) != HENKA_SUCCESS)
    {
        passed = false;
        goto cleanup;
    }
    source_root = henka_scene_create_entity_named(source, "Mesh Refresh Root");
    source_child = henka_scene_create_entity_named(source, "Mesh Refresh Child");
    if (source_root == HENKA_INVALID_ENTITY ||
        source_child == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_parent(
            source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) !=
            HENKA_SUCCESS ||
        henka_scene_set_entity_mesh(source, source_child, initial_mesh) !=
            HENKA_SUCCESS ||
        henka_scene_set_entity_local_bounds(source,source_child,
            (henka_bounds){{0,0,0},{0.5f,0.5f,0.5f}})!=HENKA_SUCCESS ||
        henka_scene_set_entity_interaction(source,source_root,
            &(henka_interaction_desc){true,6,"Inspect assembly"}) != HENKA_SUCCESS ||
        henka_scene_set_entity_interaction_proxy_parent(source,source_child,source_root) != HENKA_SUCCESS ||
        henka_prefab_create_from_scene(source, source_root, &prefab) !=
            HENKA_SUCCESS ||
        henka_prefab_get_source_id_at(
            prefab, 1U, &child_source_id) != HENKA_SUCCESS ||
        henka_scene_create(&target) != HENKA_SUCCESS ||
        henka_prefab_instantiate_with_instance(
            prefab, target, henka_transform_identity(), &instance) !=
            HENKA_SUCCESS ||
        henka_prefab_instance_get_entity_for_source_id(
            instance, child_source_id, &instance_child) != HENKA_SUCCESS ||
        henka_scene_get_entity_mesh(target, instance_child, &target_mesh) !=
            HENKA_SUCCESS ||
        target_mesh != initial_mesh)
    {
        passed = false;
        goto cleanup;
    }
    henka_entity instance_root=HENKA_INVALID_ENTITY, hit=HENKA_INVALID_ENTITY;
    const henka_ray ray={{0,0,-2},{0,0,1}};
    if (henka_prefab_instance_get_root_entity(instance,&instance_root)!=HENKA_SUCCESS ||
        henka_scene_query_interaction(target,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)!=
            HENKA_INTERACTION_RESULT_AVAILABLE || hit!=instance_root)
    {
        passed=false;
        goto cleanup;
    }

    authored_override = henka_transform_identity();
    authored_override.position = (henka_vec3){4.0f, 5.0f, 6.0f};
    if (henka_scene_set_entity_local_transform(
            target, instance_child, authored_override) != HENKA_SUCCESS ||
        henka_prefab_instance_get_local_transform_override(
            instance,
            child_source_id,
            &has_override,
            &read_override) != HENKA_SUCCESS ||
        !has_override)
    {
        passed = false;
        goto cleanup;
    }

    if (henka_scene_set_entity_mesh(source, source_child, replacement_mesh) !=
            HENKA_SUCCESS ||
        henka_scene_set_entity_name(
            source, source_child, "Mesh Refresh Child Updated") != HENKA_SUCCESS)
    {
        passed = false;
        goto cleanup;
    }
    prefab_revision = henka_prefab_get_revision(prefab);
    if (henka_prefab_refresh_from_scene(
            prefab, source, source_root) != HENKA_SUCCESS ||
        henka_prefab_get_revision(prefab) != prefab_revision + 1U)
    {
        passed = false;
        goto cleanup;
    }
    instance_prefab_revision =
        henka_prefab_instance_get_prefab_revision(instance);
    target->render_revision = UINT64_MAX;
    target->content_revision = UINT64_MAX;
    if (henka_prefab_instance_refresh(instance) != HENKA_ERROR_LIMIT ||
        henka_prefab_instance_get_prefab_revision(instance) !=
            instance_prefab_revision ||
        henka_scene_get_entity_info(target, instance_child, &target_info) !=
            HENKA_SUCCESS ||
        strcmp(target_info.name, "Mesh Refresh Child") != 0 ||
        henka_scene_get_entity_mesh(target, instance_child, &target_mesh) !=
            HENKA_SUCCESS ||
        target_mesh != initial_mesh ||
        target->render_revision != UINT64_MAX ||
        target->content_revision != UINT64_MAX ||
        henka_prefab_instance_get_local_transform_override(
            instance,
            child_source_id,
            &has_override,
            &read_override) != HENKA_SUCCESS ||
        !has_override ||
        fabsf(read_override.position.x - authored_override.position.x) > 0.0001f ||
        fabsf(read_override.position.y - authored_override.position.y) > 0.0001f ||
        fabsf(read_override.position.z - authored_override.position.z) > 0.0001f ||
        henka_prefab_instance_clear_local_transform_override(
            instance, child_source_id) != HENKA_SUCCESS ||
        henka_prefab_instance_get_local_transform_override(
            instance,
            child_source_id,
            &has_override,
            &read_override) != HENKA_SUCCESS ||
        !has_override)
    {
        passed = false;
        goto cleanup;
    }
    target->render_revision = 1U;
    target->content_revision = 1U;
    if (henka_prefab_instance_refresh(instance) != HENKA_SUCCESS ||
        henka_prefab_instance_get_prefab_revision(instance) !=
            henka_prefab_get_revision(prefab) ||
        henka_scene_get_entity_info(target, instance_child, &target_info) !=
            HENKA_SUCCESS ||
        strcmp(target_info.name, "Mesh Refresh Child Updated") != 0 ||
        henka_scene_get_entity_mesh(target, instance_child, &target_mesh) !=
            HENKA_SUCCESS ||
        target_mesh != replacement_mesh ||
        henka_prefab_instance_get_local_transform_override(
            instance,
            child_source_id,
            &has_override,
            &read_override) != HENKA_SUCCESS ||
        !has_override ||
        fabsf(read_override.position.x - authored_override.position.x) > 0.0001f ||
        fabsf(read_override.position.y - authored_override.position.y) > 0.0001f ||
        fabsf(read_override.position.z - authored_override.position.z) > 0.0001f)
    {
        passed = false;
    }

cleanup:
    henka_prefab_instance_destroy(instance);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
    henka_mesh_destroy(replacement_mesh);
    henka_mesh_destroy(initial_mesh);
    henka_engine_destroy(engine);
    HENKA_TEST_ASSERT(passed);
}

static void henka_test_prefab_instance_refresh_updates_manager_material(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_asset_manager* manager;
    henka_shader* shader = NULL;
    henka_material material;
    henka_material updated_material;
    henka_material override_material;
    henka_material read_material;
    henka_material_asset* asset = NULL;
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_prefab_instance* duplicate = NULL;
    henka_entity source_root = HENKA_INVALID_ENTITY;
    henka_entity target_root = HENKA_INVALID_ENTITY;
    henka_entity duplicate_root = HENKA_INVALID_ENTITY;
    uint64_t prefab_revision;
    uint64_t target_revision;
    uint64_t applied_revision;
    bool overridden;
    bool has_material_override;
    size_t refreshed_count;

    config.application_name = "Henka Prefab Manager Material Refresh Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    manager = henka_engine_get_asset_manager(engine);
    HENKA_TEST_ASSERT(manager != NULL);
    HENKA_TEST_ASSERT(henka_assets_load_shader(
        manager,
        "assets/shaders/basic_lit.vert",
        "assets/shaders/basic_lit.frag",
        &shader) == HENKA_SUCCESS);
    material = henka_material_default();
    material.shader = shader;
    material.name = "Managed Prefab Material";
    material.base_color = (henka_vec4){0.8f, 0.2f, 0.1f, 1.0f};
    HENKA_TEST_ASSERT(henka_assets_adopt_runtime_material(
        manager, "prefab-manager-material", &material, &asset) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Managed Material Root");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_apply_material_asset(
        source, source_root, asset, material, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab, target, henka_transform_identity(), &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &target_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_material_asset_state(
        target, target_root, &applied_revision, &overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(applied_revision == 1U && !overridden);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        target, target_root, &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.x, 0.8f, 0.0001f);

    updated_material = material;
    updated_material.base_color = (henka_vec4){0.1f, 0.7f, 0.9f, 1.0f};
    asset->material = updated_material;
    asset->revision = 2U;
    refreshed_count = 0U;
    HENKA_TEST_ASSERT(henka_assets_refresh_scene_material_bindings(
        manager, source, &refreshed_count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(refreshed_count == 1U);
    prefab_revision = henka_prefab_get_revision(prefab);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(prefab) == prefab_revision + 1U);

    target_revision = henka_scene_get_render_revision(target);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) > target_revision);
    HENKA_TEST_ASSERT(henka_scene_get_material_asset_state(
        target, target_root, &applied_revision, &overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(applied_revision == 2U && !overridden);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        target, target_root, &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.x, 0.1f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.y, 0.7f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.z, 0.9f, 0.0001f);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_prefab_revision(instance) ==
        henka_prefab_get_revision(prefab));

    target_revision = henka_scene_get_render_revision(target);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) == target_revision);

    override_material = updated_material;
    override_material.base_color = (henka_vec4){0.95f, 0.8f, 0.2f, 1.0f};
    HENKA_TEST_ASSERT(henka_prefab_instance_set_material_override(
        instance, 1U, override_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_material_override(
        instance,
        1U,
        &has_material_override,
        &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(has_material_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.x, 0.95f, 0.0001f);
    target_revision = henka_scene_get_render_revision(target);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(target) == target_revision);
    HENKA_TEST_ASSERT(henka_scene_get_material_asset_state(
        target, target_root, &applied_revision, &overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(applied_revision == 0U && overridden);

    updated_material.base_color = (henka_vec4){0.3f, 0.4f, 0.5f, 1.0f};
    asset->material = updated_material;
    asset->revision = 3U;
    refreshed_count = 0U;
    HENKA_TEST_ASSERT(henka_assets_refresh_scene_material_bindings(
        manager, source, &refreshed_count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(refreshed_count == 1U);
    prefab_revision = henka_prefab_get_revision(prefab);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(prefab) == prefab_revision + 1U);
    HENKA_TEST_ASSERT(henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_prefab_revision(instance) ==
        henka_prefab_get_revision(prefab));
    HENKA_TEST_ASSERT(henka_prefab_instance_get_material_override(
        instance,
        1U,
        &has_material_override,
        &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(has_material_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.x, 0.95f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.y, 0.8f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.z, 0.2f, 0.0001f);

    HENKA_TEST_ASSERT(henka_prefab_instance_duplicate(
        instance, &duplicate) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(duplicate != NULL);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        duplicate, &duplicate_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(duplicate_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(duplicate_root != target_root);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_material_override(
        duplicate,
        1U,
        &has_material_override,
        &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(has_material_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.x, 0.95f, 0.0001f);

    HENKA_TEST_ASSERT(henka_prefab_instance_clear_material_override(
        duplicate, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_material_override(
        duplicate,
        1U,
        &has_material_override,
        &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!has_material_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.x, 0.3f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.y, 0.4f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.z, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_material_asset_state(
        target,
        duplicate_root,
        &applied_revision,
        &overridden) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(applied_revision == 3U && !overridden);

    HENKA_TEST_ASSERT(henka_prefab_instance_get_material_override(
        instance,
        1U,
        &has_material_override,
        &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(has_material_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.x, 0.95f, 0.0001f);

    HENKA_TEST_ASSERT(henka_prefab_instance_clear_material_override(
        instance, 1U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_material_override(
        instance,
        1U,
        &has_material_override,
        &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!has_material_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_material.base_color.x, 0.3f, 0.0001f);

    henka_prefab_instance_destroy(duplicate);
    henka_prefab_instance_destroy(instance);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
    henka_engine_destroy(engine);
}

static void henka_test_prefab_indexed_capture(void)
{
    henka_scene* scene = NULL;
    henka_prefab* prefab = NULL;
    henka_entity root;
    henka_entity child;
    henka_entity external;
    henka_entity leaf;
    size_t index;
    size_t baseline = henka_memory_get_allocation_count();

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    child = henka_scene_create_entity(scene);
    external = henka_scene_create_entity(scene);
    root = henka_scene_create_entity(scene);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene, child, root,
        HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    leaf = child;
    for (index = 0U; index < 320U; ++index)
    {
        const henka_entity next = henka_scene_create_entity(scene);
        HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene, next, leaf,
            HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
        leaf = next;
    }
    for (index = 0U; index < 128U; ++index)
        HENKA_TEST_ASSERT(henka_scene_create_entity(scene) != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(scene, root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_entity_count(prefab) == 322U);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, child, &index) == HENKA_SUCCESS && index == 0U);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, root, &index) == HENKA_SUCCESS && index == 1U);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, leaf, &index) == HENKA_SUCCESS && index == 321U);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(prefab, external, &index) != HENKA_SUCCESS);
    henka_prefab_destroy(prefab);
    prefab = NULL;
    henka_memory_test_fail_after(1U);
    {
        const henka_result result = henka_prefab_create_from_scene(scene, root, &prefab);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(result == HENKA_ERROR_OUT_OF_MEMORY && prefab == NULL);
    }
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(scene, root));
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(scene, leaf));
    henka_scene_destroy(scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == baseline);
}

static void henka_test_prefab_expandable_membership(void)
{
    enum { count = 4097 };
    const char* project_root = "build/test_tmp";
    const char* relative_path = "prefabs/expandable-membership.hprefab";
    const char* path = "build/test_tmp/prefabs/expandable-membership.hprefab";
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab* loaded = NULL;
    henka_prefab* rejected = NULL;
    henka_prefab_instance* instance = NULL;
    henka_settings* settings = NULL;
    henka_entity root;
    henka_entity last = HENKA_INVALID_ENTITY;
    henka_entity mapped;
    henka_entity parent;
    henka_prefab_source_id last_id;
    size_t last_index;
    size_t index;
    const size_t baseline = henka_memory_get_allocation_count();
    bool fixture_owned = false;
    bool passed = false;
    FILE* existing = NULL;

#if defined(_WIN32)
    if (fopen_s(&existing, path, "rb") == 0 && existing != NULL)
#else
    existing = fopen(path, "rb");
    if (existing != NULL)
#endif
    {
        fclose(existing);
        goto cleanup;
    }
    if (errno != ENOENT) goto cleanup;
    if (henka_scene_create(&source) != HENKA_SUCCESS) goto cleanup;
    root = henka_scene_create_entity_named(source, "Large Prefab Root");
    if (root == HENKA_INVALID_ENTITY) goto cleanup;
    for (index = 1U; index < count; ++index)
    {
        last = henka_scene_create_entity_named(source, "Large Prefab Member");
        if (last == HENKA_INVALID_ENTITY ||
            henka_scene_set_entity_parent(source, last, root, HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS)
            goto cleanup;
    }
    if (henka_scene_set_entity_interaction_proxy_parent(source,last,root)!=HENKA_SUCCESS) goto cleanup;
    if (henka_prefab_create_from_scene(source, root, &prefab) != HENKA_SUCCESS ||
        henka_prefab_get_entity_count(prefab) != count ||
        henka_prefab_find_source_index(prefab, last, &last_index) != HENKA_SUCCESS ||
        henka_prefab_get_source_id_at(prefab, last_index, &last_id) != HENKA_SUCCESS)
        goto cleanup;
    fixture_owned = true;
    if (henka_prefab_save_file(prefab, NULL, project_root, relative_path) != HENKA_SUCCESS ||
        henka_prefab_load_file(NULL, NULL, project_root, relative_path, &loaded) != HENKA_SUCCESS ||
        henka_prefab_get_entity_count(loaded) != count ||
        henka_scene_create(&target) != HENKA_SUCCESS ||
        henka_prefab_instantiate_with_instance(loaded, target, henka_transform_identity(), &instance) != HENKA_SUCCESS ||
        henka_scene_get_entity_count(target) != count ||
        henka_prefab_instance_get_entity_for_source_id(instance, last_id, &mapped) != HENKA_SUCCESS ||
        henka_prefab_instance_get_root_entity(instance, &root) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(target, mapped, &parent) != HENKA_SUCCESS || parent != root)
        goto cleanup;
    if (henka_scene_get_entity_interaction_proxy_parent(target,mapped,&parent)!=HENKA_SUCCESS ||
        parent!=root) goto cleanup;
    /* A malicious declared count without corresponding records cannot trigger
     * a full prefab allocation. Duplicate IDs fail before dependency loads. */
    if (henka_settings_create(&settings) != HENKA_SUCCESS ||
        henka_settings_load_file(settings, path) != HENKA_SUCCESS ||
        henka_settings_get_int(settings, "prefab.format_version", 0) != 2 ||
        henka_settings_set_string(settings, "entry.1.parent_index", "2") != HENKA_SUCCESS ||
        henka_settings_set_string(settings, "entry.2.parent_index", "1") != HENKA_SUCCESS ||
        henka_settings_save_file(settings, path) != HENKA_SUCCESS ||
        henka_prefab_load_file(NULL, NULL, project_root, relative_path, &rejected) != HENKA_ERROR_INVALID_ARGUMENT ||
        rejected != NULL ||
        henka_settings_set_string(settings, "entry.1.parent_index", "0") != HENKA_SUCCESS ||
        henka_settings_set_string(settings, "entry.2.parent_index", "0") != HENKA_SUCCESS ||
        henka_settings_set_int(settings, "prefab.entity_count", 2000000) != HENKA_SUCCESS ||
        henka_settings_save_file(settings, path) != HENKA_SUCCESS ||
        henka_prefab_load_file(NULL, NULL, project_root, relative_path, &rejected) == HENKA_SUCCESS ||
        rejected != NULL ||
        henka_settings_set_int(settings, "prefab.entity_count", count) != HENKA_SUCCESS ||
        henka_settings_set_string(settings, "entry.1.source_id",
            henka_settings_get_string(settings, "entry.0.source_id", "")) != HENKA_SUCCESS ||
        henka_settings_save_file(settings, path) != HENKA_SUCCESS ||
        henka_prefab_load_file(NULL, NULL, project_root, relative_path, &rejected) == HENKA_SUCCESS ||
        rejected != NULL) goto cleanup;
    passed = true;
cleanup:
    henka_settings_destroy(settings);
    henka_prefab_instance_destroy(instance);
    henka_prefab_destroy(rejected);
    henka_prefab_destroy(loaded);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
    if (fixture_owned) (void)remove(path);
    HENKA_TEST_ASSERT(passed);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == baseline);
}

static void henka_test_prefab_asset_persistence(void)
{
    const char* project_root = "build/test_tmp";
    const char* relative_path = "prefabs/persistence_test.hprefab";
    const char* file_path = "build/test_tmp/prefabs/persistence_test.hprefab";
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab* loaded = NULL;
    henka_prefab* rejected = NULL;
    henka_prefab_instance* instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity target_root = HENKA_INVALID_ENTITY;
    henka_entity target_child = HENKA_INVALID_ENTITY;
    henka_prefab_source_id child_source_id;
    henka_prefab_source_id loaded_child_source_id;
    size_t child_index;
    henka_transform transform = henka_transform_identity();
    henka_bounds bounds = (henka_bounds){{-1.0f, -2.0f, -3.0f}, {1.0f, 2.0f, 3.0f}};
    henka_interaction_desc interaction = {true, 6.0f, "Inspect persisted prefab"};
    henka_material material = henka_material_default();
    henka_material loaded_material;
    henka_scene_object_info info;
    henka_settings* settings = NULL;
    henka_shader* inline_shader = (henka_shader*)(uintptr_t)1U;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Persisted Prefab Root");
    source_child = henka_scene_create_entity_named(source, "Persisted Prefab Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    transform.position = (henka_vec3){2.0f, 3.0f, 4.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_transform(
        source, source_child, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_tag(
        source, source_child, "persisted-part") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(
        source, source_child, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_renderer_enabled(
        source, source_child, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_flags(
        source, source_child, HENKA_SCENE_ENTITY_FLAG_HELPER) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(
        source, source_child, bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction(
        source, source_child, &interaction) == HENKA_SUCCESS);
    material.name = "Persisted Inline Material";
    material.shader = inline_shader;
    material.base_color = (henka_vec4){0.2f, 0.4f, 0.8f, 1.0f};
    material.metallic = 0.35f;
    material.roughness = 0.65f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(
        source, source_child, material) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_set_asset_path(
        prefab, relative_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(
        henka_prefab_get_asset_path(prefab), relative_path) == 0);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(
        prefab, source_child, &child_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        prefab, child_index, &child_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_save_file(
        prefab, NULL, project_root, relative_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_load_file(
        NULL, inline_shader, project_root, relative_path, &loaded) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(loaded != NULL);
    HENKA_TEST_ASSERT(strcmp(
        henka_prefab_get_asset_path(loaded), relative_path) == 0);
    HENKA_TEST_ASSERT(henka_prefab_get_entity_count(loaded) == 2U);
    HENKA_TEST_ASSERT(henka_prefab_find_source_id(
        loaded, child_source_id, &child_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        loaded, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_revision(loaded) == 2U);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        loaded, child_index, &loaded_child_source_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(loaded_child_source_id == child_source_id);

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        loaded, target, henka_transform_identity(), &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        instance, child_source_id, &target_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &target_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_info(
        target, target_child, &info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(info.name, "Persisted Prefab Child") == 0);
    HENKA_TEST_ASSERT(strcmp(info.tag, "persisted-part") == 0);
    HENKA_TEST_ASSERT(!info.visible && !info.renderer_enabled);
    HENKA_TEST_ASSERT(henka_scene_is_entity_helper(target, target_child));
    HENKA_TEST_ASSERT(henka_scene_get_entity_parent(
        target, target_child, &source_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(source_child == target_root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        target, target_child, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.y, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.z, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(
        target, target_child, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.extents.y, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction(
        target, target_child, &interaction) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(interaction.enabled);
    HENKA_TEST_ASSERT(strcmp(interaction.prompt, "Inspect persisted prefab") == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(
        target, target_child, &loaded_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(loaded_material.shader == inline_shader);
    HENKA_TEST_ASSERT(strcmp(loaded_material.name, "Persisted Inline Material") == 0);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_material.base_color.z, 0.8f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_material.metallic, 0.35f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_material.roughness, 0.65f, 0.0001f);

    HENKA_TEST_ASSERT(henka_settings_create(&settings) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_load_file(settings, file_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_get_int(settings,"prefab.format_version",0)==1);
    HENKA_TEST_ASSERT(henka_settings_set_int(
        settings, "prefab.root_index", 1) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(settings,file_path)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_load_file(NULL,inline_shader,project_root,relative_path,&rejected)
        ==HENKA_ERROR_INVALID_ARGUMENT && rejected==NULL);
    HENKA_TEST_ASSERT(henka_settings_set_int(settings,"prefab.root_index",0)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings,"entry.1.parent_index","1")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(settings,file_path)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_load_file(NULL,inline_shader,project_root,relative_path,&rejected)
        ==HENKA_ERROR_INVALID_ARGUMENT && rejected==NULL);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings,"entry.1.parent_index","0")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_int(
        settings, "prefab.format_version", 999) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(settings, file_path) == HENKA_SUCCESS);
    henka_settings_destroy(settings);
    settings = NULL;
    HENKA_TEST_ASSERT(henka_prefab_load_file(
        NULL, inline_shader, project_root, relative_path, &rejected) ==
        HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(rejected == NULL);
    HENKA_TEST_ASSERT(henka_prefab_save_file(
        prefab, NULL, project_root, relative_path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_load_file(
        NULL, inline_shader, project_root, "../outside.hprefab", &rejected) ==
        HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(rejected == NULL);

    remove(file_path);
    henka_prefab_instance_destroy(instance);
    henka_prefab_destroy(loaded);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(source);
    henka_scene_destroy(target);
}

static void henka_test_scene_active_slot_index(void)
{
    enum { count = 2049 };
    henka_scene* scene = NULL;
    henka_scene* clone = NULL;
    henka_entity handles[count];
    size_t index;
    uint64_t revision;
    const size_t baseline = henka_memory_get_allocation_count();

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    /* Both allocation boundaries must preserve an empty scene. */
    for (index = 0U; index < 2U; ++index)
    {
        henka_entity failed;
        revision = henka_scene_get_render_revision(scene);
        henka_memory_test_fail_after(index);
        failed = henka_scene_create_entity(scene);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(failed == HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene) == 0U);
        HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision);
    }
    for (index = 0U; index < count; ++index)
    {
        handles[index] = henka_scene_create_entity(scene);
        HENKA_TEST_ASSERT(handles[index] != HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, index) == handles[index]);
    }
    for (index = 0U; index < count; index += 2U)
        henka_scene_destroy_entity(scene, handles[index]);
    for (index = 0U; index < count / 2U; ++index)
        HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, index) == handles[2U * index + 1U]);
    for (index = 0U; index < count; index += 2U)
    {
        const henka_entity replacement = henka_scene_create_entity(scene);
        HENKA_TEST_ASSERT(replacement != HENKA_INVALID_ENTITY && replacement != handles[index]);
        HENKA_TEST_ASSERT(!henka_scene_is_entity_valid(scene, handles[index]));
        handles[index] = replacement;
    }
    for (index = 0U; index < count; ++index)
        HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, index) == handles[index]);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, count) == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_clone(scene, &clone) == HENKA_SUCCESS);
    henka_scene_destroy_entity(clone, handles[0]);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(clone, 0U) == handles[1]);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, 0U) == handles[0]);
    henka_scene_destroy(clone);
    henka_scene_destroy(scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == baseline);
}

static void henka_test_scene_indexed_hierarchy(void)
{
    enum { count = 1025 };
    henka_scene* scene = NULL;
    henka_scene* clone = NULL;
    henka_entity root;
    henka_entity children[count];
    henka_entity observed;
    henka_entity reused;
    henka_transform transform = henka_transform_identity();
    size_t index;
    size_t actual;
    const size_t baseline = henka_memory_get_allocation_count();

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    root = henka_scene_create_entity(scene);
    for (index = 0U; index < count; ++index)
    {
        children[index] = henka_scene_create_entity(scene);
        HENKA_TEST_ASSERT(children[index] != HENKA_INVALID_ENTITY);
    }
    /* Deliberately reparent in reverse order. Enumeration stays slot ordered. */
    for (index = count; index != 0U; --index)
        HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene, children[index - 1U],
            root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(scene, root, &actual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual == count);
    for (index = 0U; index < count; ++index)
    {
        HENKA_TEST_ASSERT(henka_scene_get_entity_child_at_index(scene, root, index, &observed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(observed == children[index]);
    }
    henka_scene_destroy_entity(scene, children[10]);
    reused = henka_scene_create_entity(scene);
    HENKA_TEST_ASSERT(reused != HENKA_INVALID_ENTITY && reused != children[10]);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(scene, reused, root,
        HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_at_index(scene, root, 10U, &observed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(observed == reused);
    HENKA_TEST_ASSERT(henka_scene_clone(scene, &clone) == HENKA_SUCCESS);
    transform.position.x = 7.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(clone, root, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(clone, reused, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, 7.0f, 0.0001f);
    henka_scene_destroy_entity(clone, root);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(clone, HENKA_INVALID_ENTITY, &actual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual == count);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_at_index(clone, HENKA_INVALID_ENTITY, 10U, &observed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(observed == reused);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(clone, reused, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.x, 7.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(scene, root, &actual) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(actual == count);
    henka_scene_destroy(clone);
    henka_scene_destroy(scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == baseline);
}

static void henka_test_scene_child_enumeration(void)
{
    henka_scene* scene;
    henka_entity root;
    henka_entity first_child;
    henka_entity stale_child;
    henka_entity third_child;
    henka_entity replacement_child;
    henka_entity listed;
    size_t count;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    root = henka_scene_create_entity_named(scene, "Enumeration Root");
    first_child = henka_scene_create_entity_named(scene, "Enumeration First");
    stale_child = henka_scene_create_entity_named(scene, "Enumeration Stale");
    third_child = henka_scene_create_entity_named(scene, "Enumeration Third");
    replacement_child = henka_scene_create_entity_named(scene, "Enumeration Replacement");
    HENKA_TEST_ASSERT(root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(first_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(stale_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(third_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(replacement_child != HENKA_INVALID_ENTITY);

    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, first_child, root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, stale_child, root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, third_child, root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, replacement_child, root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(scene, root, &count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(count == 4U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_at_index(
        scene, root, 0U, &listed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(listed == first_child);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_at_index(
        scene, root, 3U, &listed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(listed == replacement_child);
    listed = HENKA_INVALID_ENTITY;
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_at_index(
        scene, root, 4U, &listed) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(listed == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(
        scene, HENKA_INVALID_ENTITY, &count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(count == 1U);

    henka_scene_destroy_entity(scene, stale_child);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(
        scene, stale_child, &count) == HENKA_ERROR_INVALID_ARGUMENT);
    replacement_child = henka_scene_create_entity_named(scene, "Enumeration Reused");
    HENKA_TEST_ASSERT(replacement_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene, replacement_child, root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(scene, root, &count) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(count == 4U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_at_index(
        scene, root, 1U, &listed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(listed == replacement_child);

    count = 42U;
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(
        scene, (henka_entity)0x1234U, &count) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(count == 0U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_count(scene, root, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_entity_child_at_index(
        scene, (henka_entity)0x1234U, 0U, &listed) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(listed == HENKA_INVALID_ENTITY);

    henka_scene_destroy(scene);
}

static void henka_test_prefab_revision_capacity_transaction(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity target_parent;
    henka_entity root_entity = HENKA_INVALID_ENTITY;
    henka_prefab_instance* instance = NULL;
    size_t target_count;
    uint64_t render_revision;
    uint64_t content_revision;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Capacity Root");
    source_child = henka_scene_create_entity_named(source, "Capacity Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    target_parent = henka_scene_create_entity_named(target, "Capacity Parent");
    HENKA_TEST_ASSERT(target_parent != HENKA_INVALID_ENTITY);
    target_count = henka_scene_get_entity_count(target);

    render_revision = UINT64_MAX - UINT64_C(1);
    content_revision = UINT64_MAX - UINT64_C(1);
    target->render_revision = render_revision;
    target->content_revision = content_revision;
    HENKA_TEST_ASSERT(henka_scene_has_render_revision_capacity(target, 1U));
    HENKA_TEST_ASSERT(!henka_scene_has_render_revision_capacity(target, 2U));

    HENKA_TEST_ASSERT(henka_prefab_instantiate(
        prefab,
        target,
        henka_transform_identity(),
        &root_entity) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(root_entity == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == target_count);
    HENKA_TEST_ASSERT(target->render_revision == render_revision);
    HENKA_TEST_ASSERT(target->content_revision == content_revision);

    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab,
        target,
        henka_transform_identity(),
        &instance) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(instance == NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == target_count);
    HENKA_TEST_ASSERT(target->render_revision == render_revision);
    HENKA_TEST_ASSERT(target->content_revision == content_revision);

    HENKA_TEST_ASSERT(henka_prefab_instantiate_under_parent(
        prefab,
        target,
        target_parent,
        henka_transform_identity(),
        &root_entity) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(root_entity == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == target_count);
    HENKA_TEST_ASSERT(target->render_revision == render_revision);
    HENKA_TEST_ASSERT(target->content_revision == content_revision);

    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
}

static void henka_test_prefab_allocation_failure_transaction(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity instance_root = HENKA_INVALID_ENTITY;
    henka_entity seed_entity;
    henka_entity stale_entity;
    henka_entity probe_entity;
    size_t target_count;
    size_t failure_budget;
    size_t instance_index;
    henka_entity instance_entity;
    bool observed_failure = false;
    bool observed_identity_advancement = false;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Allocation Root");
    source_child = henka_scene_create_entity_named(source, "Allocation Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source, source_child, source_root, HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_tag(
        source, source_child, "allocation-child") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);

    for (failure_budget = 0U; failure_budget < 64U; ++failure_budget)
    {
        uint64_t render_revision_before;
        uint64_t content_revision_before;
        henka_result result;

        HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
        seed_entity = henka_scene_create_entity_named(target, "Allocation Seed");
        stale_entity = henka_scene_create_entity_named(target, "Allocation Stale");
        HENKA_TEST_ASSERT(seed_entity != HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(stale_entity != HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(seed_entity != stale_entity);
        henka_scene_destroy_entity(target, stale_entity);
        HENKA_TEST_ASSERT(!henka_scene_is_entity_valid(target, stale_entity));
        target_count = henka_scene_get_entity_count(target);
        render_revision_before = henka_scene_get_render_revision(target);
        content_revision_before = target->content_revision;
        instance = NULL;
        henka_memory_test_fail_after(failure_budget);
        result = henka_prefab_instantiate_with_instance(
            prefab,
            target,
            henka_transform_identity(),
            &instance);
        henka_memory_test_disable_failures();

        if (result == HENKA_ERROR_OUT_OF_MEMORY)
        {
            observed_failure = true;
            HENKA_TEST_ASSERT(instance == NULL);
            HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == target_count);
            HENKA_TEST_ASSERT(
                henka_scene_get_render_revision(target) == render_revision_before);
            HENKA_TEST_ASSERT(
                target->content_revision == content_revision_before);

            /*
             * A partial publication may reuse stale_entity's slot before
             * failing. Rollback must consume that generation so a later
             * allocation cannot resurrect the stale opaque identity.
             */
            probe_entity = henka_scene_create_entity_named(target, "Post-failure Probe");
            HENKA_TEST_ASSERT(probe_entity != HENKA_INVALID_ENTITY);
            if (probe_entity != stale_entity)
            {
                observed_identity_advancement = true;
            }
            henka_scene_destroy_entity(target, probe_entity);
        }
        else
        {
            HENKA_TEST_ASSERT(result == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(instance != NULL);
            HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
                instance, &instance_root) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(instance_root != HENKA_INVALID_ENTITY);
            for (instance_index = 0U;
                instance_index < henka_prefab_instance_get_entity_count(instance);
                ++instance_index)
            {
                HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_at(
                    instance, instance_index, &instance_entity) == HENKA_SUCCESS);
                henka_scene_destroy_entity(target, instance_entity);
            }
            henka_prefab_instance_destroy(instance);
            instance = NULL;
            HENKA_TEST_ASSERT(henka_scene_get_entity_count(target) == target_count);
        }
        henka_scene_destroy(target);
        target = NULL;
    }

    HENKA_TEST_ASSERT(observed_failure);
    HENKA_TEST_ASSERT(observed_identity_advancement);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(source);
}

static void henka_test_prefab_instance_refresh_reconciles_membership(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity source_extra;
    henka_entity instance_root = HENKA_INVALID_ENTITY;
    henka_entity original_root = HENKA_INVALID_ENTITY;
    henka_entity instance_child = HENKA_INVALID_ENTITY;
    henka_entity instance_extra = HENKA_INVALID_ENTITY;
    henka_prefab_source_id child_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_prefab_source_id extra_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    size_t source_index = SIZE_MAX;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Membership Root");
    source_child = henka_scene_create_entity_named(source, "Membership Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source,
        source_child,
        source_root,
        HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(
        prefab, source_child, &source_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        prefab, source_index, &child_id) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab,
        target,
        henka_transform_identity(),
        &instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &original_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        instance, child_id, &instance_child) == HENKA_SUCCESS);

    source_extra = henka_scene_create_entity_named(source, "Membership Extra");
    HENKA_TEST_ASSERT(source_extra != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source,
        source_extra,
        source_root,
        HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(
        prefab, source_extra, &source_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        prefab, source_index, &extra_id) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_prefab_instance_get_entity_count(instance) == 3U);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &instance_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance_root == original_root);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        instance, child_id, &instance_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        instance, extra_id, &instance_extra) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance_extra != HENKA_INVALID_ENTITY);

    henka_scene_destroy_entity(source, source_child);
    HENKA_TEST_ASSERT(henka_prefab_refresh_from_scene(
        prefab, source, source_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_prefab_instance_get_entity_count(instance) == 2U);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_valid(
        target, instance_child));
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        instance, child_id, &instance_child) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        instance, &instance_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(instance_root == original_root);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        instance, extra_id, &instance_extra) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_prefab_instance_refresh(instance) == HENKA_SUCCESS);

    henka_prefab_instance_destroy(instance);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
}

static void henka_test_prefab_instance_duplicate_and_detach(void)
{
    henka_scene* source = NULL;
    henka_scene* target = NULL;
    henka_prefab* prefab = NULL;
    henka_prefab_instance* original = NULL;
    henka_prefab_instance* duplicate = NULL;
    henka_entity source_root;
    henka_entity source_child;
    henka_entity original_root = HENKA_INVALID_ENTITY;
    henka_entity duplicate_root = HENKA_INVALID_ENTITY;
    henka_entity original_child = HENKA_INVALID_ENTITY;
    henka_entity duplicate_child = HENKA_INVALID_ENTITY;
    henka_prefab_source_id child_id = HENKA_INVALID_PREFAB_SOURCE_ID;
    henka_transform override_transform = henka_transform_identity();
    henka_transform duplicate_override = henka_transform_identity();
    bool has_override = false;
    size_t source_index = SIZE_MAX;

    HENKA_TEST_ASSERT(henka_scene_create(&source) == HENKA_SUCCESS);
    source_root = henka_scene_create_entity_named(source, "Duplicate Root");
    source_child = henka_scene_create_entity_named(source, "Duplicate Child");
    HENKA_TEST_ASSERT(source_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(source_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        source,
        source_child,
        source_root,
        HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_create_from_scene(
        source, source_root, &prefab) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_find_source_index(
        prefab, source_child, &source_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_get_source_id_at(
        prefab, source_index, &child_id) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_scene_create(&target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instantiate_with_instance(
        prefab,
        target,
        henka_transform_identity(),
        &original) == HENKA_SUCCESS);

    override_transform.position = (henka_vec3){7.0f, 8.0f, 9.0f};
    HENKA_TEST_ASSERT(henka_prefab_instance_set_local_transform_override(
        original, child_id, override_transform) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_prefab_instance_duplicate(
        original, &duplicate) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(duplicate != NULL);

    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        original, &original_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_root_entity(
        duplicate, &duplicate_root) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(original_root != duplicate_root);

    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        original, child_id, &original_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_prefab_instance_get_entity_for_source_id(
        duplicate, child_id, &duplicate_child) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(original_child != duplicate_child);

    HENKA_TEST_ASSERT(henka_prefab_instance_get_local_transform_override(
        duplicate,
        child_id,
        &has_override,
        &duplicate_override) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(has_override);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        duplicate_override.position.x, 7.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        duplicate_override.position.y, 8.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        duplicate_override.position.z, 9.0f, 0.0001f);

    HENKA_TEST_ASSERT(
        henka_prefab_instance_detach(&duplicate) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(duplicate == NULL);
    HENKA_TEST_ASSERT(
        henka_scene_is_entity_valid(target, duplicate_root));
    HENKA_TEST_ASSERT(
        henka_scene_is_entity_valid(target, duplicate_child));

    henka_prefab_instance_destroy(original);
    henka_prefab_destroy(prefab);
    henka_scene_destroy(target);
    henka_scene_destroy(source);
}
static void henka_test_scene_render_settings(void)
{
    henka_scene* scene;
    henka_scene_render_settings settings;
    henka_scene_render_settings read_back;
    henka_scene_render_settings invalid;
    uint64_t revision;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    settings = henka_scene_render_settings_default();
    HENKA_TEST_ASSERT(henka_scene_get_render_settings(scene, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_vec3_length(read_back.light_direction),
        1.0f,
        0.0001f);
    settings.light_direction = (henka_vec3){-0.62f, -1.24f, -0.31f};
    settings.light_color = (henka_vec3){0.82f, 0.71f, 0.63f};
    settings.light_intensity = 4.0f;
    settings.ambient_color = (henka_vec3){0.21f, 0.25f, 0.31f};
    settings.fog = (henka_scene_fog_desc){
        true,
        HENKA_SCENE_FOG_EXPONENTIAL,
        (henka_vec3){0.08f, 0.12f, 0.18f},
        5.0f,
        70.0f,
        0.025f};
    HENKA_TEST_ASSERT(henka_scene_render_settings_validate(&settings) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_render_settings(scene, settings) == HENKA_SUCCESS);
    revision = henka_scene_get_render_revision(scene);
    HENKA_TEST_ASSERT(henka_scene_get_render_settings(scene, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_vec3_length(read_back.light_direction),
        1.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.light_intensity, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT(read_back.fog.enabled);
    HENKA_TEST_ASSERT(read_back.fog.mode == HENKA_SCENE_FOG_EXPONENTIAL);
    HENKA_TEST_ASSERT(henka_scene_set_render_settings(scene, read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision);

    invalid = read_back;
    invalid.light_direction = (henka_vec3){0.0f, 0.0f, 0.0f};
    HENKA_TEST_ASSERT(
        henka_scene_set_render_settings(scene, invalid) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_render_settings(scene, &invalid) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(invalid.light_intensity, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT(invalid.fog.enabled);
    invalid = read_back;
    invalid.light_direction = (henka_vec3){0.0f, -5.0e-7f, 0.0f};
    HENKA_TEST_ASSERT(henka_scene_set_render_settings(scene, invalid) == HENKA_ERROR_INVALID_ARGUMENT);
    henka_scene_set_light_direction(scene, invalid.light_direction);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision);
    HENKA_TEST_ASSERT(henka_scene_get_render_settings(scene, &invalid) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(invalid.light_direction.x, read_back.light_direction.x, 0.0001f);

    scene->render_revision = UINT64_MAX;
    scene->content_revision = UINT64_MAX;
    settings.light_intensity = 5.0f;
    HENKA_TEST_ASSERT(henka_scene_set_render_settings(scene, settings) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(henka_scene_get_render_settings(scene, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.light_intensity, 4.0f, 0.0001f);
    henka_scene_destroy(scene);
}

static void henka_test_scene_render_resources(void)
{
    henka_scene* scene;
    henka_scene_render_resources resources;
    henka_scene_render_resources read_back;
    henka_scene_render_resources invalid;
    uint64_t revision;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    resources = henka_scene_render_resources_default();
    resources.local_light_active[1] = true;
    resources.local_lights[1] = (henka_scene_light_desc){
        HENKA_SCENE_LIGHT_SPOT,
        {1.0f, 2.0f, 3.0f},
        {0.0f, -1.0f, -1.0f},
        {1.0f, 0.8f, 0.6f},
        20.0f,
        12.0f,
        0.9f,
        0.65f,
        true, {0}};
    resources.reflection_probe_active[2] = true;
    resources.reflection_probes[2] = (henka_scene_reflection_probe_desc){
        {0.0f, 1.0f, -2.0f},
        {4.0f, 2.0f, 5.0f},
        1.0f,
        true,
        true};
    HENKA_TEST_ASSERT(
        henka_scene_render_resources_validate(&resources) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_scene_set_render_resources(scene, resources) == HENKA_SUCCESS);
    revision = henka_scene_get_render_revision(scene);
    HENKA_TEST_ASSERT(
        henka_scene_get_render_resources(scene, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_back.local_light_active[1]);
    HENKA_TEST_ASSERT(!read_back.local_light_active[0]);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        read_back.local_lights[1].direction.y,
        -1.0f / sqrtf(2.0f),
        0.0001f);
    HENKA_TEST_ASSERT(read_back.reflection_probe_active[2]);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        read_back.reflection_probes[2].extents.z,
        5.0f,
        0.0001f);
    HENKA_TEST_ASSERT(
        henka_scene_set_render_resources(scene, read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision);

    invalid = read_back;
    invalid.local_lights[1].range = 0.0f;
    HENKA_TEST_ASSERT(
        henka_scene_set_render_resources(scene, invalid) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(
        henka_scene_get_render_resources(scene, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        read_back.local_lights[1].range,
        12.0f,
        0.0001f);

    scene->render_revision = UINT64_MAX;
    scene->content_revision = UINT64_MAX;
    HENKA_TEST_ASSERT(
        henka_scene_set_render_resources(scene, resources) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(
        henka_scene_get_render_resources(scene, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_back.local_light_active[1]);
    henka_scene_destroy(scene);
}

static void henka_test_scene_ray_interval(float origin_z, float slope)
{
    henka_scene* scene = NULL;
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    const henka_entity target = henka_scene_create_entity_named(scene, "Inspection panel");
    const henka_bounds bounds = {{0,0,0},{1,1,1}};
    const henka_interaction_desc action = {true, 4.0f, "Inspect"};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene, target, bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction(scene, target, &action) == HENKA_SUCCESS);
    henka_ray ray = {{slope == 0 ? 0 : -copysignf(1.00001f, slope),0,origin_z},{slope,0,-1}};
    henka_entity hit = HENKA_INVALID_ENTITY;
    float distance = 0;
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &hit, &distance) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit == target && distance == origin_z - 1.0f);
    HENKA_TEST_ASSERT(henka_scene_ray_intersects_bounds(ray, bounds, distance, NULL));
    HENKA_TEST_ASSERT(!henka_scene_ray_intersects_bounds(ray, bounds, nextafterf(distance, 0.0f), NULL));
    const henka_vec3 observer = {0,0,2};
    HENKA_TEST_ASSERT(henka_scene_query_interaction(scene, ray, HENKA_INVALID_ENTITY,
        observer, &hit) == HENKA_INTERACTION_RESULT_AVAILABLE && hit == target);
    HENKA_TEST_ASSERT(henka_scene_find_available_interaction(scene, ray, HENKA_INVALID_ENTITY,
        observer, &hit) && hit == target);
    ray.origin.x = 1.00001f;
    ray.direction.x = 0;
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &hit, NULL) == HENKA_ERROR_UNKNOWN);
    ray.direction.x = 0.000005f;
    HENKA_TEST_ASSERT(!henka_scene_find_available_interaction(scene, ray, HENKA_INVALID_ENTITY,
        observer, &hit));
    henka_scene_destroy(scene);
}

void henka_test_scene(void)
{
    henka_test_scene_ray_interval(3.5f, 0.000005f);
    henka_test_scene_ray_interval(3.5f, -0.000005f);
    henka_test_scene_ray_interval(2000000.0f, 0);
    henka_bounds bounds;
    henka_camera camera;
    uint32_t flags;
    henka_scene* scene;
    henka_scene* cloned_scene;
    henka_entity found;
    henka_entity first;
    henka_entity helper;
    henka_entity listed;
    henka_ray ray;
    henka_scene_object_info info;
    char interaction_prompt[] = "Inspect sample";
    henka_material material;
    char material_name[] = "Mutable Material";
    char overlong_text[HENKA_MAX_SCENE_TEXT_BYTES + 2U];
    henka_entity second;
    henka_entity selection_root;
    henka_entity selection_child;
    henka_interaction_desc interaction;
    henka_interaction_desc read_interaction;
    henka_material read_material;
    const henka_material_asset* material_asset;
    const henka_material_asset* read_material_asset;
    henka_transform transform;
    henka_transform read_back;
    henka_scene_environment_desc environment;
    henka_scene_environment_desc read_environment;
    henka_scene_environment_desc invalid_environment;
    henka_scene_fog_desc fog;
    henka_scene_fog_desc read_fog;
    henka_mesh* read_mesh;
    henka_scene_light_desc light;
    henka_scene_light_desc read_light;
    henka_scene_lod_desc lod;
    henka_scene_lod_desc read_lod;
    henka_scene_reflection_probe_desc reflection_probe;
    henka_scene_reflection_probe_desc read_reflection_probe;
    uint32_t reflection_probe_indices[HENKA_SCENE_MAX_REFLECTION_PROBES];
    uint32_t reflection_probe_index;
    uint32_t light_indices[HENKA_SCENE_MAX_LOCAL_LIGHTS];
    uint32_t light_index;

    henka_test_scene_render_settings();
    henka_test_scene_render_resources();
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene != NULL);
    HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.intensity, 1.5f, 0.0001f);
    HENKA_TEST_ASSERT(read_environment.moon.enabled);
    HENKA_TEST_ASSERT(read_environment.stars.enabled);
    environment = (henka_scene_environment_desc){
        .ground_color={0.02f, 0.03f, 0.05f},
        .horizon_color={0.14f, 0.18f, 0.24f},
        .zenith_color={0.06f, 0.09f, 0.16f},
        .intensity=2.0f};
    HENKA_TEST_ASSERT(henka_scene_set_environment(scene, environment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.horizon_color.y, 0.18f, 0.0001f);
    environment.intensity = 17.0f;
    HENKA_TEST_ASSERT(henka_scene_set_environment(scene, environment) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.intensity, 2.0f, 0.0001f);
    environment = henka_scene_environment_default();
    environment.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    environment.sun.manual_direction = false;
    environment.time_of_day_enabled = true;
    environment.time_of_day_hours = 6.0f;
    HENKA_TEST_ASSERT(henka_scene_set_environment(scene, environment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_advance_environment_time(scene, 60.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.time_of_day_hours, 8.4f, 0.0001f);
    {
        henka_scene_precipitation_desc weather = {0};
        henka_scene_precipitation_desc read_weather = {0};
        henka_scene* weather_clone = NULL;
        uint64_t revision = henka_scene_get_render_revision(scene);
        HENKA_TEST_ASSERT(henka_scene_get_precipitation(scene, &read_weather) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_weather.rain, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT(henka_scene_advance_precipitation(scene, 1.0f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision);
        weather.rain = 1.0f;
        weather.snow = 0.5f;
        weather.wind = (henka_vec2){2.0f, -3.0f};
        weather.storm_strength = 0.4f;
        weather.storm_phase = 15.5f;
        HENKA_TEST_ASSERT(henka_scene_set_precipitation(scene, weather) == HENKA_SUCCESS);
        revision=henka_scene_get_render_revision(scene);
        HENKA_TEST_ASSERT(henka_scene_set_precipitation(scene, weather) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene)==revision);
        HENKA_TEST_ASSERT(henka_scene_advance_precipitation(scene, 1.0f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_precipitation(scene, &read_weather) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_weather.rain_offset.x, 2.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_weather.rain_offset.y, 238.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_weather.snow_offset.y, 254.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_weather.snow_offset.z, 253.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_weather.storm_phase, 0.5f, 0.0001f);
        HENKA_TEST_ASSERT(henka_scene_clone(scene, &weather_clone) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_advance_precipitation(scene, -1.0f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_precipitation(scene, &read_weather) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_weather.rain_offset.y, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_weather.storm_phase, 15.5f, 0.0001f);
        HENKA_TEST_ASSERT(henka_scene_get_precipitation(weather_clone, &read_weather) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_weather.storm_phase, 0.5f, 0.0001f);
        henka_scene_destroy(weather_clone);
        revision = henka_scene_get_render_revision(scene);
        weather.snow = NAN;
        HENKA_TEST_ASSERT(henka_scene_set_precipitation(scene, weather) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_scene_advance_precipitation(scene, 86401.0f) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision);
        HENKA_TEST_ASSERT(henka_scene_set_precipitation(scene, (henka_scene_precipitation_desc){0}) == HENKA_SUCCESS);
    }
    {
        henka_scene_environment_desc weather = environment;
        uint64_t weather_revision;
        weather.clouds = henka_scene_cloud_default();
        weather.clouds.enabled = true;
        weather.cloud_geometry = HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL;
        weather.clouds.horizontal_scale = 100.0f;
        weather.clouds.wind = (henka_vec2){20.0f, -10.0f};
        weather.clouds.offset = (henka_vec2){255.0f, 0.5f};
        weather.aerial_perspective_density = 0.001f;
        HENKA_TEST_ASSERT(henka_scene_set_environment(scene, weather) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_advance_environment_time(scene, 10.0f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.offset.x, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.offset.y, 255.5f, 0.0001f);
        HENKA_TEST_ASSERT(henka_scene_advance_environment_time(scene, -10.0f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.offset.x, 255.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.offset.y, 0.5f, 0.0001f);
        HENKA_TEST_ASSERT(read_environment.cloud_geometry == HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL);
        {
            henka_scene_weather_state state;
            henka_scene_environment_desc invalid = read_environment;
            const uint64_t revision = henka_scene_get_render_revision(scene);
            HENKA_TEST_ASSERT(henka_scene_get_weather(scene, &state) == HENKA_SUCCESS);
            state.clouds.base_height = -5.0f;
            HENKA_TEST_ASSERT(henka_scene_apply_weather(scene, &state) == HENKA_ERROR_INVALID_ARGUMENT);
            invalid.clouds.base_height = -5.0f;
            HENKA_TEST_ASSERT(henka_scene_set_environment(scene, invalid) == HENKA_ERROR_INVALID_ARGUMENT);
            invalid = read_environment;
            invalid.cloud_geometry = (henka_scene_cloud_geometry)2;
            HENKA_TEST_ASSERT(henka_scene_set_environment(scene, invalid) == HENKA_ERROR_INVALID_ARGUMENT);
            HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == revision);
            HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(read_environment.cloud_geometry == HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL);
            HENKA_TEST_ASSERT(read_environment.clouds.base_height == weather.clouds.base_height);
        }
        weather_revision = henka_scene_get_render_revision(scene);
        weather.clouds.thickness = 0.0f;
        HENKA_TEST_ASSERT(henka_scene_set_environment(scene, weather) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == weather_revision);
        HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(read_environment.clouds.thickness > 0.0f);
        {
            henka_scene_environment_desc clear = henka_scene_environment_default();
            henka_scene_environment_desc storm = read_environment;
            henka_scene_environment_desc next = storm;
            const float current_time = read_environment.time_of_day_hours;
            storm.clouds.offset.x = 255.0f;
            next.clouds.offset.x = 1.0f;
            next.clouds.density = 4.0f;
            next.aerial_perspective_density = 0.003f;
            HENKA_TEST_ASSERT(henka_scene_blend_weather(scene, &storm, &next, 0.5f) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.offset.x, 0.0f, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.density,
                (storm.clouds.density + next.clouds.density) * 0.5f, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.aerial_perspective_density, 0.002f, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.time_of_day_hours, current_time, 0.0001f);
            HENKA_TEST_ASSERT(henka_scene_blend_weather(scene, &clear, &next, 0.5f) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(read_environment.clouds.enabled);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.density, 2.0f, 0.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.thickness, next.clouds.thickness, 0.0001f);
            HENKA_TEST_ASSERT(henka_scene_blend_weather(scene, &clear, &next, 0.0f) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(!read_environment.clouds.enabled);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.thickness, 0.0f, 0.0001f);
            HENKA_TEST_ASSERT(henka_scene_blend_weather(scene, &clear, &next, 1.0f) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.clouds.density, 4.0f, 0.0001f);
            HENKA_TEST_ASSERT(read_environment.cloud_geometry == HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL);
            weather_revision = henka_scene_get_render_revision(scene);
            HENKA_TEST_ASSERT(henka_scene_blend_weather(scene, &clear, &next, -0.1f) == HENKA_ERROR_INVALID_ARGUMENT);
            next.clouds.thickness = 0.0f;
            HENKA_TEST_ASSERT(henka_scene_blend_weather(scene, &clear, &next, 0.5f) == HENKA_ERROR_INVALID_ARGUMENT);
            HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == weather_revision);
        }
        HENKA_TEST_ASSERT(henka_scene_set_environment(scene, environment) == HENKA_SUCCESS);
    }
    {
        henka_scene_environment_desc orbital_environment = henka_scene_environment_default();
        orbital_environment.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
        orbital_environment.sun.manual_direction = true;
        orbital_environment.sun.direction = henka_vec3_normalize((henka_vec3){0.25f, -0.8f, 0.5f});
        orbital_environment.moon.enabled = true;
        orbital_environment.moon.manual_direction = false;
        HENKA_TEST_ASSERT(henka_scene_set_environment(scene, orbital_environment) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_vec3_dot(read_environment.sun.direction, read_environment.moon.direction),
            -1.0f,
            0.0001f);
    }
    environment.time_of_day_enabled = true;
    environment.time_of_day_hours = 8.4f;
    HENKA_TEST_ASSERT(henka_scene_set_environment(scene, environment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
    invalid_environment = read_environment;
    invalid_environment.atmosphere.rayleigh_scattering = -1.0f;
    HENKA_TEST_ASSERT(henka_scene_set_environment(scene, invalid_environment) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.time_of_day_hours, 8.4f, 0.0001f);
    invalid_environment = read_environment;
    invalid_environment.moon.intensity = -1.0f;
    HENKA_TEST_ASSERT(henka_scene_set_environment(scene, invalid_environment) == HENKA_ERROR_INVALID_ARGUMENT);
    {
        henka_scene_environment_preset preset;
        const char* preset_label;
        for (preset = HENKA_SCENE_ENVIRONMENT_PRESET_CLEAR_MIDDAY;
             preset < HENKA_SCENE_ENVIRONMENT_PRESET_COUNT;
             ++preset)
        {
            preset_label = henka_scene_environment_preset_get_label(preset);
            HENKA_TEST_ASSERT(preset_label != NULL);
            HENKA_TEST_ASSERT(strcmp(preset_label, "Unknown") != 0);
            HENKA_TEST_ASSERT(henka_scene_set_environment_preset(scene, preset) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(read_environment.mode == HENKA_SCENE_ENVIRONMENT_PROCEDURAL);
            HENKA_TEST_ASSERT(!read_environment.time_of_day_enabled);
            HENKA_TEST_ASSERT(read_environment.sun.manual_direction ==
                (preset == HENKA_SCENE_ENVIRONMENT_PRESET_ALIEN_HAZE));
            if (preset == HENKA_SCENE_ENVIRONMENT_PRESET_MOONLIT_NIGHT)
            {
                /* Both celestial descriptors use incident light directions.
                 * At midnight the opposite moon must illuminate from above. */
                HENKA_TEST_ASSERT(read_environment.moon.direction.y < -0.95f);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(scene->light_intensity, 0.0f, 0.0001f);
            }
        }
        invalid_environment = read_environment;
        HENKA_TEST_ASSERT(henka_scene_set_environment_preset(
            scene,
            (henka_scene_environment_preset)HENKA_SCENE_ENVIRONMENT_PRESET_COUNT) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_scene_get_environment(scene, &read_environment) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(read_environment.intensity, invalid_environment.intensity, 0.0001f);
    }
    light = (henka_scene_light_desc){
        HENKA_SCENE_LIGHT_POINT,
        (henka_vec3){1.0f, 2.0f, 3.0f},
        (henka_vec3){0.0f, -1.0f, 0.0f},
        (henka_vec3){1.0f, 0.8f, 0.6f},
        20.0f,
        12.0f,
        1.0f,
        0.5f,
        true, {0}};
    HENKA_TEST_ASSERT(henka_scene_add_light(scene, light, &light_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(light_index < HENKA_SCENE_MAX_LOCAL_LIGHTS);
    HENKA_TEST_ASSERT(henka_scene_get_light(scene, light_index, &read_light) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_light.position.x, 1.0f, 0.0001f);
    light.type = HENKA_SCENE_LIGHT_SPOT;
    light.inner_cone_cosine = 0.8f;
    light.outer_cone_cosine = 0.9f;
    HENKA_TEST_ASSERT(henka_scene_update_light(scene, light_index, light) == HENKA_ERROR_INVALID_ARGUMENT);
    light.outer_cone_cosine = 0.5f;
    HENKA_TEST_ASSERT(henka_scene_update_light(scene, light_index, light) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_remove_light(scene, light_index) == HENKA_SUCCESS);
    light.enabled = true;
    light.type = HENKA_SCENE_LIGHT_POINT;
    for (light_index = 0U; light_index < HENKA_SCENE_MAX_LOCAL_LIGHTS; ++light_index)
    {
        HENKA_TEST_ASSERT(henka_scene_add_light(scene, light, &light_indices[light_index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_scene_add_light(scene, light, &light_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(light_index==HENKA_SCENE_MAX_LOCAL_LIGHTS);
    HENKA_TEST_ASSERT(henka_scene_get_light_count(scene)==HENKA_SCENE_MAX_LOCAL_LIGHTS+1U);
    HENKA_TEST_ASSERT(henka_scene_get_light(scene,light_index,&read_light)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_remove_light(scene,light_index)==HENKA_SUCCESS);
    for (light_index = 0U; light_index < HENKA_SCENE_MAX_LOCAL_LIGHTS; ++light_index)
    {
        HENKA_TEST_ASSERT(henka_scene_remove_light(scene, light_indices[light_index]) == HENKA_SUCCESS);
    }
    reflection_probe = (henka_scene_reflection_probe_desc){
        (henka_vec3){0.0f, 1.0f, -2.0f},
        (henka_vec3){4.0f, 2.0f, 5.0f},
        1.0f,
        true,
        true};
    HENKA_TEST_ASSERT(henka_scene_add_reflection_probe(scene, reflection_probe, &reflection_probe_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(reflection_probe_index == 0U);
    HENKA_TEST_ASSERT(henka_scene_get_reflection_probe(scene, reflection_probe_index, &read_reflection_probe) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_reflection_probe.extents.z, 5.0f, 0.0001f);
    reflection_probe.position.x = 2.0f;
    HENKA_TEST_ASSERT(henka_scene_update_reflection_probe(scene, reflection_probe_index, reflection_probe) == HENKA_SUCCESS);
    reflection_probe.extents.x = 0.0f;
    HENKA_TEST_ASSERT(henka_scene_update_reflection_probe(scene, reflection_probe_index, reflection_probe) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_remove_reflection_probe(scene, reflection_probe_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_reflection_probe(scene, reflection_probe_index, &read_reflection_probe) == HENKA_ERROR_INVALID_ARGUMENT);
    reflection_probe.extents.x = 4.0f;
    for (reflection_probe_index = 0U; reflection_probe_index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++reflection_probe_index)
    {
        HENKA_TEST_ASSERT(henka_scene_add_reflection_probe(scene, reflection_probe, &reflection_probe_indices[reflection_probe_index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_scene_add_reflection_probe(scene, reflection_probe, &reflection_probe_index) == HENKA_ERROR_LIMIT);
    for (reflection_probe_index = 0U; reflection_probe_index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++reflection_probe_index)
    {
        HENKA_TEST_ASSERT(henka_scene_remove_reflection_probe(scene, reflection_probe_indices[reflection_probe_index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_scene_get_fog(scene, &read_fog) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!read_fog.enabled);
    fog = (henka_scene_fog_desc){
        true,
        HENKA_SCENE_FOG_EXPONENTIAL,
        (henka_vec3){0.18f, 0.21f, 0.26f},
        6.0f,
        64.0f,
        0.02f};
    HENKA_TEST_ASSERT(henka_scene_set_fog(scene, fog) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_fog(scene, &read_fog) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_fog.enabled);
    HENKA_TEST_ASSERT(read_fog.mode == HENKA_SCENE_FOG_EXPONENTIAL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_fog.end_distance, 64.0f, 0.0001f);
    fog.end_distance = 5.0f;
    HENKA_TEST_ASSERT(henka_scene_set_fog(scene, fog) == HENKA_ERROR_INVALID_ARGUMENT);
    fog.end_distance = 64.0f;
    fog.mode = (henka_scene_fog_mode)99;
    HENKA_TEST_ASSERT(henka_scene_set_fog(scene, fog) == HENKA_ERROR_INVALID_ARGUMENT);
    fog.mode = (henka_scene_fog_mode)-1;
    HENKA_TEST_ASSERT(henka_scene_set_fog(scene, fog) == HENKA_ERROR_INVALID_ARGUMENT);
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD,
        16.0f / 9.0f,
        0.1f,
        100.0f);
    HENKA_TEST_ASSERT(henka_scene_set_camera(scene, &camera) == HENKA_SUCCESS);
    camera.aspect_ratio = 0.0f;
    HENKA_TEST_ASSERT(henka_scene_set_camera(scene, &camera) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene) == 0U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, 0U) == HENKA_INVALID_ENTITY);

    first = henka_scene_create_entity_named(scene, "Ground");
    second = henka_scene_create_entity(scene);
    HENKA_TEST_ASSERT(first != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(second != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(scene, first, &found) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == first);
    HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(scene, second, first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(scene, second, &found) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == first);
    HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(scene, first, second) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(scene, second, HENKA_INVALID_ENTITY) == HENKA_ERROR_INVALID_ARGUMENT);
    selection_root = henka_scene_create_entity_named(scene, "Selection Root");
    selection_child = henka_scene_create_entity_named(scene, "Selection Child");
    HENKA_TEST_ASSERT(selection_root != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(selection_child != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(
        scene, selection_child, selection_root) == HENKA_SUCCESS);
    henka_scene_destroy_entity(scene, selection_root);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_valid(scene, selection_root));
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(scene, selection_child));
    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(
        scene, selection_child, &found) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == selection_child);
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(scene, first));
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(scene, second));
    HENKA_TEST_ASSERT(henka_scene_clear_entity_mesh(scene, first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene, first, &read_mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_mesh == NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene) == 3U);
    lod = (henka_scene_lod_desc){0};
    HENKA_TEST_ASSERT(henka_scene_set_entity_lod(scene, first, lod) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_lod(scene, first, &read_lod) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_lod.level_count == 0U);
    lod.level_count = 1U;
    lod.max_distances[0] = 32.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_lod(scene, first, lod) == HENKA_ERROR_INVALID_ARGUMENT);
    listed = henka_scene_get_entity_at_index(scene, 0U);
    HENKA_TEST_ASSERT(listed == first);
    listed = henka_scene_get_entity_at_index(scene, 1U);
    HENKA_TEST_ASSERT(listed == second);
    listed = henka_scene_get_entity_at_index(scene, 2U);
    HENKA_TEST_ASSERT(listed == selection_child);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, 3U) == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_is_entity_visible(scene, first));
    HENKA_TEST_ASSERT(strcmp(henka_scene_get_entity_name(scene, first), "Ground") == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_name(scene, second) == NULL);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_name(scene, "Ground", &found) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == first);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_name(scene, "Missing", &found) == HENKA_ERROR_UNKNOWN);

    transform = henka_transform_identity();
    transform.position.x = 5.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, first, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, first, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.position.x, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_translate_entity(scene, first, (henka_vec3){-2.0f, 1.0f, 0.5f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, first, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.position.x, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.position.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_rotate_entity(scene, first, henka_quat_from_axis_angle((henka_vec3){0.0f, 1.0f, 0.0f}, 90.0f * HENKA_DEG_TO_RAD)) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_scale_entity(scene, first, (henka_vec3){2.0f, -1.0f, 0.5f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, first, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.scale.x, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.scale.y, -1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.scale.z, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_scale_entity(scene, first, (henka_vec3){1.0f, 0.0f, 1.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, first, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.scale.y, -1.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene, first, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_visible(scene, first));
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene, first, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_is_entity_visible(scene, first));
    HENKA_TEST_ASSERT(henka_scene_set_entity_name(scene, second, "Marker") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_scene_get_entity_name(scene, second), "Marker") == 0);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_name(scene, "Marker", &found) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == second);
    HENKA_TEST_ASSERT(henka_scene_set_entity_tag(scene, second, "marker") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_scene_get_entity_tag(scene, second), "marker") == 0);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_tag(scene, "marker", &found) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == second);
    helper = henka_scene_create_entity_named(scene, "Transform Gizmo");
    HENKA_TEST_ASSERT(helper != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_scene_set_entity_flags(scene, helper, HENKA_SCENE_ENTITY_FLAG_HELPER) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_is_entity_helper(scene, helper));
    HENKA_TEST_ASSERT(henka_scene_get_entity_flags(scene, helper, &flags) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT((flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U);
    HENKA_TEST_ASSERT(henka_scene_set_entity_selection_owner(scene, second, helper) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_set_entity_flags(
        scene,
        first,
        HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_is_entity_transform_locked(scene, first));
    HENKA_TEST_ASSERT(henka_scene_get_entity_flags(scene, first, &flags) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT((flags & HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED) != 0U);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_transform_locked(scene, second));
    bounds = (henka_bounds){{0.0f, 0.5f, 0.0f}, {0.5f, 0.5f, 0.5f}};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene, second, bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_bounds(scene, second, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.extents.x, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(
        scene,
        second,
        (henka_bounds){{0.0f, 0.0f, 0.0f}, {-1.0f, 1.0f, 1.0f}}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(
        scene,
        second,
        (henka_bounds){{NAN, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}}) == HENKA_ERROR_INVALID_ARGUMENT);
    bounds = (henka_bounds){{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}};
    HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene, helper, bounds) == HENKA_SUCCESS);
    transform = henka_transform_identity();
    transform.rotation = (henka_quat){FLT_MAX, FLT_MAX, FLT_MAX, FLT_MAX};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, helper, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, helper, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.rotation.x, 0.5f, 0.0002f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.rotation.w, 0.5f, 0.0002f);
    transform = henka_transform_identity();
    transform.position.x = FLT_MAX;
    transform.scale = (henka_vec3){FLT_MAX, 1.0f, 1.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, helper, transform) == HENKA_ERROR_INVALID_ARGUMENT);
    bounds = (henka_bounds){{9.0f, 9.0f, 9.0f}, {8.0f, 8.0f, 8.0f}};
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_bounds(
        scene,
        HENKA_INVALID_ENTITY,
        &bounds) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.x, 0.0f, 0.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.extents.x, 0.0f, 0.0f);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){10.0f, 0.0f, 0.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, helper, transform) == HENKA_SUCCESS);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){1.0f, 0.0f, 0.0f};
    transform.rotation = henka_quat_from_axis_angle((henka_vec3){0.0f, 1.0f, 0.0f}, 45.0f * HENKA_DEG_TO_RAD);
    transform.scale = (henka_vec3){-2.0f, 1.0f, 0.5f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, second, transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, second, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(read_back.scale.x, -2.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_bounds(scene, second, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(bounds.extents.x > 0.5f);
    HENKA_TEST_ASSERT(bounds.extents.z > 0.25f);
    material = henka_material_default();
    material.name = material_name;
    material.shader = (henka_shader*)(uintptr_t)1U;
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene, second, material) == HENKA_SUCCESS);
    material_name[0] = 'X';
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(scene, second, &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(read_material.name, "Mutable Material") == 0);
    material_asset = (const henka_material_asset*)(uintptr_t)0x1234U;
    read_material_asset = NULL;
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset(
        scene, second, &read_material_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_material_asset == NULL);
    HENKA_TEST_ASSERT(henka_scene_set_entity_material_asset(
        scene, second, material_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset(
        scene, second, &read_material_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_material_asset == material_asset);
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene, second, material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset(
        scene, second, &read_material_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_material_asset == material_asset);
    HENKA_TEST_ASSERT(henka_scene_set_entity_material_asset(
        scene, second, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material_asset(
        scene, second, &read_material_asset) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_material_asset == NULL);
    material.base_color.x = NAN;
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene, second, material) == HENKA_ERROR_INVALID_ARGUMENT);
    material.base_color.x = 1.0f;
    material.use_texture = true;
    material.base_color_texture = NULL;
    HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene, second, material) == HENKA_ERROR_INVALID_ARGUMENT);

    interaction = (henka_interaction_desc){true, 3.5f, interaction_prompt};
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction(scene, second, &interaction) == HENKA_SUCCESS);
    _Static_assert(sizeof(interaction_prompt)>=sizeof("Changed prompt"),"fixture buffer");
    memcpy(interaction_prompt,"Changed prompt",sizeof("Changed prompt"));
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction(scene, second, &read_interaction) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_interaction.enabled);
    HENKA_TEST_ASSERT(strcmp(read_interaction.prompt, "Inspect sample") == 0);
    interaction.max_distance = -1.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction(scene, second, &interaction) == HENKA_ERROR_INVALID_ARGUMENT);
    interaction.max_distance = NAN;
    HENKA_TEST_ASSERT(henka_scene_set_entity_interaction(scene, second, &interaction) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_can_interact(scene, second, (henka_vec3){NAN, 0.0f, 0.0f}) == HENKA_INTERACTION_RESULT_UNAVAILABLE);
    HENKA_TEST_ASSERT(henka_scene_can_interact(scene, second, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_INTERACTION_RESULT_AVAILABLE);
    HENKA_TEST_ASSERT(henka_scene_get_entity_info(scene, second, &info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(info.entity == second);
    HENKA_TEST_ASSERT(strcmp(info.tag, "marker") == 0);
    ray.origin = (henka_vec3){1.0f, 0.5f, 3.0f};
    ray.direction = (henka_vec3){0.0f, 0.0f, 0.0f};
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &found, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    ray.direction = (henka_vec3){NAN, 0.0f, -1.0f};
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &found, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    ray.origin = (henka_vec3){NAN, 0.5f, 3.0f};
    ray.direction = (henka_vec3){0.0f, 0.0f, -1.0f};
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &found, NULL) == HENKA_ERROR_INVALID_ARGUMENT);

    ray.origin = (henka_vec3){1.0f, 0.5f, 3.0f};
    ray.direction = henka_vec3_normalize((henka_vec3){0.0f, 0.0f, -1.0f});
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &found, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == second);
    ray.direction = (henka_vec3){0.0f, 0.0f, -FLT_MAX};
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &found, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == second);
    ray.direction = (henka_vec3){0.0f, 0.0f, -FLT_MIN};
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &found, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == second);
    HENKA_TEST_ASSERT(henka_scene_translate_entity(scene, second, (henka_vec3){2.0f, 0.0f, -1.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_bounds(scene, second, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.x, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(bounds.center.z, -1.0f, 0.0001f);
    ray.origin = (henka_vec3){3.0f, 0.5f, 2.0f};
    ray.direction = henka_vec3_normalize((henka_vec3){0.0f, 0.0f, -1.0f});
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &found, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == second);
    HENKA_TEST_ASSERT(henka_scene_scale_entity(scene, second, (henka_vec3){1.5f, 2.0f, 1.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_bounds(scene, second, &bounds) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(bounds.extents.x > 0.75f);
    HENKA_TEST_ASSERT(bounds.extents.y >= 1.0f);
    ray.origin = (henka_vec3){10.0f, 0.0f, 3.0f};
    ray.direction = henka_vec3_normalize((henka_vec3){0.0f, 0.0f, -1.0f});
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &found, NULL) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene, second, false) == HENKA_SUCCESS);
    ray.origin = (henka_vec3){3.0f, 0.5f, 2.0f};
    ray.direction = henka_vec3_normalize((henka_vec3){0.0f, 0.0f, -1.0f});
    HENKA_TEST_ASSERT(henka_scene_pick_entity(scene, ray, &found, NULL) == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(henka_scene_set_entity_visible(scene, second, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_name(scene, second, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_name(scene, second) == NULL);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, HENKA_INVALID_ENTITY, &read_back) == HENKA_ERROR_INVALID_ARGUMENT);
    transform = henka_transform_identity();
    transform.position.x = NAN;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene, second, transform) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_translate_entity(scene, HENKA_INVALID_ENTITY, (henka_vec3){1.0f, 0.0f, 0.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_rotate_entity(scene, HENKA_INVALID_ENTITY, henka_quat_identity()) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_scale_entity(scene, second, (henka_vec3){INFINITY, 1.0f, 1.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_scene_find_entity_by_name(scene, NULL, &found) == HENKA_ERROR_INVALID_ARGUMENT);
    memset(overlong_text, 'n', sizeof(overlong_text));
    overlong_text[sizeof(overlong_text) - 1U] = '\0';
    HENKA_TEST_ASSERT(henka_scene_set_entity_name(scene, second, overlong_text) == HENKA_ERROR_INVALID_ARGUMENT);

    cloned_scene = NULL;
    HENKA_TEST_ASSERT(henka_scene_clone(scene, &cloned_scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(cloned_scene != NULL);
    HENKA_TEST_ASSERT(cloned_scene != scene);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(cloned_scene) ==
        henka_scene_get_entity_count(scene));
    HENKA_TEST_ASSERT(henka_scene_is_entity_valid(cloned_scene, second));
    HENKA_TEST_ASSERT(henka_scene_get_entity_info(cloned_scene, second, &info) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(info.entity == second);
    HENKA_TEST_ASSERT(info.tag != NULL && strcmp(info.tag, "marker") == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_material(cloned_scene, second, &read_material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(read_material.name, material_name) == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_interaction(cloned_scene, second, &read_interaction) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_interaction.prompt != NULL && strcmp(read_interaction.prompt, "Inspect sample") == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(cloned_scene, second, &found) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == first);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        cloned_scene,
        second,
        (henka_transform){
            (henka_vec3){42.0f, 0.0f, 0.0f},
            henka_quat_identity(),
            (henka_vec3){1.0f, 1.0f, 1.0f}}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, second, &read_back) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(read_back.position.x != 42.0f);
    henka_scene_destroy(cloned_scene);

    henka_scene_destroy_entity(scene, first);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_valid(scene, first));
    HENKA_TEST_ASSERT(henka_scene_get_entity_selection_owner(scene, second, &found) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(found == second);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene) == 3U);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, 0U) == second);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, 1U) == helper);
    HENKA_TEST_ASSERT(henka_scene_get_entity_at_index(scene, 2U) == selection_child);

    henka_scene_destroy(scene);

    henka_test_sprite_prefab_capture_guard();
    henka_test_prefab_interaction_links();
    henka_test_scene_capacity_growth();
    henka_test_scene_revision_exhaustion();
    henka_test_scene_hierarchy();
    henka_test_scene_extended_lights();
    henka_test_scene_deep_hierarchy();
    henka_test_scene_child_enumeration();
    henka_test_scene_indexed_hierarchy();
    henka_test_scene_active_slot_index();
    henka_test_prefab_snapshot_and_transaction();
    henka_test_presentation_update_compatibility();
    henka_test_prefab_instance_mapping();
    henka_test_prefab_instance_destroy_entities();
    henka_test_prefab_revision_refresh();
    henka_test_prefab_source_local_identity();
    henka_test_prefab_instance_source_mapping();
    henka_test_prefab_instance_transform_overrides();
    henka_test_prefab_instance_refresh_preserves_overrides();
    henka_test_prefab_instance_refresh_reconciles_membership();
    henka_test_prefab_instance_duplicate_and_detach();
    henka_test_prefab_instance_refresh_recovers_scene_edit();
    henka_test_prefab_instance_refresh_updates_source_mesh();
    henka_test_prefab_instance_refresh_updates_manager_material();
    henka_test_prefab_asset_persistence();
    henka_test_prefab_expandable_membership();
    henka_test_prefab_indexed_capture();
    henka_test_prefab_revision_capacity_transaction();
    henka_test_prefab_allocation_failure_transaction();
}

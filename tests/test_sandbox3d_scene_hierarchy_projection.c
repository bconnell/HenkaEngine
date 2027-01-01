#include <stdio.h>
#include <string.h>
#include <henka/memory.h>

#include <henka/core.h>
#include <henka/scene.h>

#include "../examples/sandbox3d/scene_hierarchy_projection.h"

static bool include_non_helpers(
    const henka_scene* scene,
    henka_entity entity,
    void* context)
{
    (void)context;
    return scene != NULL && entity != HENKA_INVALID_ENTITY &&
        !henka_scene_is_entity_helper(scene, entity);
}

static bool include_named_nodes(
    const henka_scene* scene, henka_entity entity, void* context)
{
    size_t* visits = (size_t*)context;
    const char* name = henka_scene_get_entity_name(scene, entity);
    ++(*visits);
    return name != NULL && strcmp(name, "Included") == 0;
}

static bool verify_deep_projection(void)
{
    enum { NODE_COUNT = 96 };
    henka_scene* scene = NULL;
    henka_entity nodes[NODE_COUNT];
    sandbox3d_scene_hierarchy_row rows[NODE_COUNT];
    size_t count = 0U, visits = 0U, before_projection;
    bool passed = false;
    if (henka_scene_create(&scene) != HENKA_SUCCESS) return false;
    for (size_t index = 0U; index < NODE_COUNT; ++index)
    {
        nodes[index] = henka_scene_create_entity_named(scene,
            index % 2U == 0U ? "Included" : "Excluded");
        if (nodes[index] == HENKA_INVALID_ENTITY ||
            (index > 0U && henka_scene_set_entity_parent(scene, nodes[index],
                nodes[index - 1U], HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS))
        {
            goto done;
        }
    }
    before_projection = henka_memory_get_allocation_count();
    if (sandbox3d_scene_hierarchy_projection_build(scene, include_named_nodes,
            &visits, rows, NODE_COUNT, &count) != HENKA_SUCCESS ||
        count != NODE_COUNT / 2U || visits != NODE_COUNT ||
        henka_memory_get_allocation_count() != before_projection)
    {
        fprintf(stderr, "deep complete projection: count=%zu visits=%zu\n", count, visits);
        goto done;
    }
    for (size_t index = 0U; index < count; ++index)
    {
        if (rows[index].entity != nodes[index * 2U] || rows[index].depth != index)
        {
            goto done;
        }
    }
    visits = 0U;
    /* Failure must not publish a partial visible count. */
    if (sandbox3d_scene_hierarchy_projection_build(scene, include_named_nodes,
            &visits, rows, 1U, &count) != HENKA_ERROR_LIMIT || count != 0U ||
        henka_memory_get_allocation_count() != before_projection)
    {
        fprintf(stderr, "failed projection published count=%zu\n", count);
        goto done;
    }
    visits = 0U;
    /* Exhaust a caller buffer after the traversal has grown beyond inline
     * storage; its temporary allocation must still be released. */
    if (sandbox3d_scene_hierarchy_projection_build(scene, include_named_nodes,
            &visits, rows, 40U, &count) != HENKA_ERROR_LIMIT || count != 0U ||
        visits <= 64U || henka_memory_get_allocation_count() != before_projection)
    {
        fprintf(stderr, "deep capacity failure leaked temporary traversal state\n");
        goto done;
    }
    passed = true;
done:
    henka_scene_destroy(scene);
    return passed;
}

static size_t find_row(
    const sandbox3d_scene_hierarchy_row* rows,
    size_t count,
    henka_entity entity)
{
    size_t index;
    for (index = 0U; index < count; ++index)
    {
        if (rows[index].entity == entity)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

int main(void)
{
    henka_scene* scene = NULL;
    sandbox3d_scene_hierarchy_row rows[16];
    size_t count = 0U;
    size_t index;
    henka_entity root_a;
    henka_entity child_a1;
    henka_entity grandchild_a1;
    henka_entity child_a2;
    henka_entity root_b;
    henka_entity child_b1;
    henka_entity duplicate_a;
    henka_entity duplicate_b;
    henka_entity helper;
    int result = 1;

    if (henka_scene_create(&scene) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene hierarchy projection setup failed\n");
        return 1;
    }
    root_a = henka_scene_create_entity_named(scene, "Root A");
    child_a1 = henka_scene_create_entity_named(scene, "Child");
    grandchild_a1 = henka_scene_create_entity_named(scene, "Grandchild");
    child_a2 = henka_scene_create_entity_named(scene, "Child");
    root_b = henka_scene_create_entity_named(scene, "Root B");
    child_b1 = henka_scene_create_entity_named(scene, "Child");
    duplicate_a = henka_scene_create_entity_named(scene, "Duplicate");
    duplicate_b = henka_scene_create_entity_named(scene, "Duplicate");
    helper = henka_scene_create_entity_named(scene, "Editor Helper");
    if (root_a == HENKA_INVALID_ENTITY || child_a1 == HENKA_INVALID_ENTITY ||
        grandchild_a1 == HENKA_INVALID_ENTITY || child_a2 == HENKA_INVALID_ENTITY ||
        root_b == HENKA_INVALID_ENTITY || child_b1 == HENKA_INVALID_ENTITY ||
        duplicate_a == HENKA_INVALID_ENTITY || duplicate_b == HENKA_INVALID_ENTITY ||
        helper == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_flags(scene, helper, HENKA_SCENE_ENTITY_FLAG_HELPER) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(scene, child_a1, root_a, HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(scene, grandchild_a1, child_a1, HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(scene, child_a2, root_a, HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(scene, child_b1, root_b, HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene hierarchy projection graph setup failed\n");
        goto cleanup;
    }

    if (sandbox3d_scene_hierarchy_projection_build(
            scene,
            include_non_helpers,
            NULL,
            rows,
            16U,
            &count) != HENKA_SUCCESS || count != 8U)
    {
        fprintf(stderr, "scene hierarchy projection did not build the authored tree\n");
        goto cleanup;
    }

    if (rows[0].entity != root_a || rows[0].depth != 0U ||
        rows[1].entity != child_a1 || rows[1].depth != 1U ||
        rows[2].entity != grandchild_a1 || rows[2].depth != 2U ||
        rows[3].entity != child_a2 || rows[3].depth != 1U ||
        rows[4].entity != root_b || rows[4].depth != 0U ||
        rows[5].entity != child_b1 || rows[5].depth != 1U ||
        rows[6].entity != duplicate_a || rows[6].depth != 0U ||
        rows[7].entity != duplicate_b || rows[7].depth != 0U ||
        find_row(rows, count, duplicate_a) == find_row(rows, count, duplicate_b))
    {
        fprintf(stderr, "scene hierarchy projection ordering or identity failed\n");
        goto cleanup;
    }

    {
        henka_entity next = HENKA_INVALID_ENTITY;
        if (henka_scene_get_entity_next_sibling(scene, child_a1, &next) != HENKA_SUCCESS ||
            next != child_a2 ||
            henka_scene_get_entity_next_sibling(scene, child_a2, &next) != HENKA_SUCCESS ||
            next != HENKA_INVALID_ENTITY ||
            henka_scene_get_entity_next_sibling(scene, root_a, &next) != HENKA_SUCCESS ||
            next != root_b ||
            henka_scene_get_entity_next_sibling(scene, HENKA_INVALID_ENTITY, &next) != HENKA_ERROR_INVALID_ARGUMENT ||
            next != HENKA_INVALID_ENTITY ||
            henka_scene_get_entity_next_sibling(scene, root_a, NULL) != HENKA_ERROR_INVALID_ARGUMENT)
        {
            fprintf(stderr, "native ordered sibling iteration contract failed\n");
            goto cleanup;
        }
    }

    /* A search keeps matching live owners and their visible ancestors in
     * canonical order. It must not merge duplicate names or mutate the scene. */
    if (sandbox3d_scene_hierarchy_projection_filter(
            scene, "gRaNdChIlD", rows, &count) != HENKA_SUCCESS ||
        count != 3U || rows[0].entity != root_a || rows[0].depth != 0U ||
        rows[1].entity != child_a1 || rows[1].depth != 1U ||
        rows[2].entity != grandchild_a1 || rows[2].depth != 2U)
    {
        fprintf(stderr, "hierarchy search failed to retain the matching ancestor chain\n");
        goto cleanup;
    }
    if (sandbox3d_scene_hierarchy_projection_build(
            scene, include_non_helpers, NULL, rows, 16U, &count) != HENKA_SUCCESS ||
        sandbox3d_scene_hierarchy_projection_filter(
            scene, "child", rows, &count) != HENKA_SUCCESS || count != 6U ||
        rows[0].entity != root_a || rows[1].entity != child_a1 ||
        rows[2].entity != grandchild_a1 || rows[3].entity != child_a2 ||
        rows[4].entity != root_b || rows[5].entity != child_b1)
    {
        fprintf(stderr, "hierarchy search failed across independent sibling subtrees\n");
        goto cleanup;
    }
    if (sandbox3d_scene_hierarchy_projection_build(
            scene, include_non_helpers, NULL, rows, 16U, &count) != HENKA_SUCCESS ||
        sandbox3d_scene_hierarchy_projection_filter(
            scene, "DUPLICATE", rows, &count) != HENKA_SUCCESS || count != 2U ||
        rows[0].entity != duplicate_a || rows[1].entity != duplicate_b)
    {
        fprintf(stderr, "hierarchy search lost duplicate-name identities\n");
        goto cleanup;
    }
    if (sandbox3d_scene_hierarchy_projection_build(
            scene, include_non_helpers, NULL, rows, 16U, &count) != HENKA_SUCCESS ||
        sandbox3d_scene_hierarchy_projection_filter(
            scene, "not in this scene", rows, &count) != HENKA_SUCCESS || count != 0U ||
        sandbox3d_scene_hierarchy_projection_build(
            scene, include_non_helpers, NULL, rows, 16U, &count) != HENKA_SUCCESS ||
        sandbox3d_scene_hierarchy_projection_filter(
            scene, "", rows, &count) != HENKA_SUCCESS || count != 8U ||
        henka_scene_get_entity_count(scene) != 9U)
    {
        fprintf(stderr, "empty or unmatched hierarchy search changed authoritative identities\n");
        goto cleanup;
    }

    if (henka_scene_set_entity_parent(
            scene,
            child_a1,
            root_b,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_scene_hierarchy_projection_build(
            scene,
            include_non_helpers,
            NULL,
            rows,
            16U,
            &count) != HENKA_SUCCESS ||
        rows[find_row(rows, count, child_a1)].depth != 1U ||
        rows[find_row(rows, count, grandchild_a1)].depth != 2U)
    {
        fprintf(stderr, "scene hierarchy projection did not follow reparenting\n");
        goto cleanup;
    }

    if (henka_scene_set_entity_parent(
            scene,
            child_a1,
            HENKA_INVALID_ENTITY,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_scene_hierarchy_projection_build(
            scene,
            include_non_helpers,
            NULL,
            rows,
            16U,
            &count) != HENKA_SUCCESS ||
        rows[find_row(rows, count, child_a1)].depth != 0U ||
        rows[find_row(rows, count, grandchild_a1)].depth != 1U)
    {
        fprintf(stderr, "scene hierarchy projection did not follow unparenting\n");
        goto cleanup;
    }

    henka_scene_destroy_entity(scene, duplicate_a);
    {
        henka_entity next = root_a;
        if (henka_scene_get_entity_next_sibling(scene, duplicate_a, &next) !=
                HENKA_ERROR_INVALID_ARGUMENT || next != HENKA_INVALID_ENTITY)
        {
            fprintf(stderr, "native sibling iteration accepted a stale entity\n");
            goto cleanup;
        }
    }
    if (sandbox3d_scene_hierarchy_projection_build(
            scene,
            include_non_helpers,
            NULL,
            rows,
            16U,
            &count) != HENKA_SUCCESS ||
        find_row(rows, count, duplicate_a) != SIZE_MAX ||
        find_row(rows, count, duplicate_b) == SIZE_MAX)
    {
        fprintf(stderr, "scene hierarchy projection retained a deleted identity\n");
        goto cleanup;
    }

    for (index = 0U; index < count; ++index)
    {
        if (rows[index].entity == helper)
        {
            fprintf(stderr, "scene hierarchy projection exposed an editor helper\n");
            goto cleanup;
        }
    }
    if (!verify_deep_projection())
    {
        fprintf(stderr, "deep projection order, callback count, ownership or failed-count contract failed\n");
        goto cleanup;
    }
    result = 0;

cleanup:
    henka_scene_destroy(scene);
    return result;
}

#include "scene_hierarchy_projection.h"

#include <henka/memory.h>
#include <string.h>

/* Common shallow scenes need no additional heap storage. Deeper trees use
 * an exact scene-count allocation; the inline array is not a depth limit. */
#define SANDBOX3D_HIERARCHY_INLINE_ANCESTORS 64U

henka_result sandbox3d_scene_hierarchy_projection_build(
    const henka_scene* scene,
    sandbox3d_scene_hierarchy_include_fn include,
    void* context,
    sandbox3d_scene_hierarchy_row* rows,
    size_t row_capacity,
    size_t* out_row_count)
{
    bool inline_ancestors[SANDBOX3D_HIERARCHY_INLINE_ANCESTORS];
    bool* ancestors = inline_ancestors;
    size_t entity_count;
    size_t root_count;
    size_t visited = 0U;
    size_t count = 0U;
    size_t visible_depth = 0U;
    size_t stack_depth = 0U;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_result result;

    if (out_row_count == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_row_count = 0U;
    if (scene == NULL || include == NULL || rows == NULL || row_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    entity_count = henka_scene_get_entity_count(scene);
    result = henka_scene_get_entity_child_count(scene, HENKA_INVALID_ENTITY, &root_count);
    if (result != HENKA_SUCCESS) return result;
    if (root_count == 0U)
    {
        return entity_count == 0U ? HENKA_SUCCESS : HENKA_ERROR_INVALID_STATE;
    }
    result = henka_scene_get_entity_child_at_index(scene, HENKA_INVALID_ENTITY, 0U, &entity);
    if (result != HENKA_SUCCESS) return result;

    /* Preorder traversal follows canonical first-child and next-sibling
     * identities. Each owner is visited once; only the inclusion bit for
     * each active ancestor is retained, avoiding recursive C stack growth. */
    while (entity != HENKA_INVALID_ENTITY)
    {
        bool included;
        size_t child_count;
        if (visited >= entity_count)
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto done;
        }
        ++visited;
        included = include(scene, entity, context);
        if (included)
        {
            if (count >= row_capacity)
            {
                result = HENKA_ERROR_LIMIT;
                goto done;
            }
            rows[count].entity = entity;
            rows[count].depth = visible_depth;
            ++count;
        }
        result = henka_scene_get_entity_child_count(scene, entity, &child_count);
        if (result != HENKA_SUCCESS) goto done;
        if (child_count > 0U)
        {
            if (stack_depth >= entity_count)
            {
                result = HENKA_ERROR_INVALID_STATE;
                goto done;
            }
            if (ancestors == inline_ancestors &&
                stack_depth == SANDBOX3D_HIERARCHY_INLINE_ANCESTORS)
            {
                ancestors = henka_calloc(entity_count, sizeof(*ancestors));
                if (ancestors == NULL)
                {
                    result = HENKA_ERROR_OUT_OF_MEMORY;
                    goto done;
                }
                memcpy(ancestors, inline_ancestors, sizeof(inline_ancestors));
            }
            ancestors[stack_depth++] = included;
            if (included) ++visible_depth;
            result = henka_scene_get_entity_child_at_index(scene, entity, 0U, &entity);
            if (result != HENKA_SUCCESS) goto done;
            continue;
        }

        for (;;)
        {
            henka_entity next = HENKA_INVALID_ENTITY;
            result = henka_scene_get_entity_next_sibling(scene, entity, &next);
            if (result != HENKA_SUCCESS) goto done;
            if (next != HENKA_INVALID_ENTITY || stack_depth == 0U)
            {
                entity = next;
                break;
            }
            result = henka_scene_get_entity_parent(scene, entity, &entity);
            if (result != HENKA_SUCCESS) goto done;
            if (entity == HENKA_INVALID_ENTITY)
            {
                result = HENKA_ERROR_INVALID_STATE;
                goto done;
            }
            if (ancestors[--stack_depth]) --visible_depth;
        }
    }
    result = visited == entity_count ? HENKA_SUCCESS : HENKA_ERROR_INVALID_STATE;
    if (result == HENKA_SUCCESS) *out_row_count = count;
done:
    if (ancestors != inline_ancestors) henka_free(ancestors);
    return result;
}

static unsigned char sandbox3d_scene_hierarchy_fold_ascii(unsigned char value)
{
    return value >= (unsigned char)'A' && value <= (unsigned char)'Z'
        ? (unsigned char)(value + ((unsigned char)'a' - (unsigned char)'A'))
        : value;
}

static bool sandbox3d_scene_hierarchy_name_contains(
    const char* name,
    const char* query)
{
    const unsigned char* start = (const unsigned char*)name;
    const unsigned char* needle = (const unsigned char*)query;

    for (; *start != 0U; ++start)
    {
        const unsigned char* text = start;
        const unsigned char* match = needle;
        while (*text != 0U && *match != 0U &&
            sandbox3d_scene_hierarchy_fold_ascii(*text) ==
                sandbox3d_scene_hierarchy_fold_ascii(*match))
        {
            ++text;
            ++match;
        }
        if (*match == 0U)
        {
            return true;
        }
    }
    return false;
}

henka_result sandbox3d_scene_hierarchy_projection_filter(
    const henka_scene* scene,
    const char* query,
    sandbox3d_scene_hierarchy_row* rows,
    size_t* in_out_row_count)
{
    size_t count;
    size_t index;
    size_t write_index;
    size_t ancestor_depth = 0U;
    bool retain_ancestor = false;

    if (scene == NULL || query == NULL || rows == NULL ||
        in_out_row_count == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    count = *in_out_row_count;
    if (count > henka_scene_get_entity_count(scene))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (*query == '\0' || count == 0U)
    {
        return HENKA_SUCCESS;
    }

    /* Check the transient projection before changing its caller-owned rows. */
    for (index = 0U; index < count; ++index)
    {
        if (!henka_scene_is_entity_valid(scene, rows[index].entity) ||
            rows[index].depth >= count ||
            (index == 0U && rows[index].depth != 0U) ||
            (index > 0U && rows[index].depth > rows[index - 1U].depth + 1U))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    /* Reverse traversal retains each matching row's ancestor chain without
     * a second hierarchy, per-row allocations, or changes to entity identity.
     * The kept rows are compacted into the suffix before moving them forward. */
    write_index = count;
    for (index = count; index > 0U; --index)
    {
        const sandbox3d_scene_hierarchy_row row = rows[index - 1U];
        const char* name = henka_scene_get_entity_name(scene, row.entity);
        if (sandbox3d_scene_hierarchy_name_contains(name != NULL ? name : "Object", query) ||
            (retain_ancestor && row.depth < ancestor_depth))
        {
            rows[--write_index] = row;
            ancestor_depth = row.depth;
            retain_ancestor = row.depth > 0U;
        }
    }
    for (index = 0U; index < count - write_index; ++index)
    {
        rows[index] = rows[write_index + index];
    }
    *in_out_row_count = count - write_index;
    return HENKA_SUCCESS;
}

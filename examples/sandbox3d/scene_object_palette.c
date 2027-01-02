#include "scene_object_palette.h"
#include "editor_layout.h"

#include <math.h>
#include <string.h>

static const sandbox3d_scene_palette_category_desc g_categories[] = {
    {"scene_palette_geometry", "geometry", "Geometry"},
    {"scene_palette_forms", "forms", "Forms"},
    {"scene_palette_architecture", "architecture", "Build"},
    {"scene_palette_environment", "environment", "World"},
    {"scene_palette_gameplay", "gameplay", "Gameplay"}
};

#define ITEM(category,report,id,label,tooltip,prefix,icon,action,cube) \
    {SANDBOX3D_SCENE_PALETTE_##category, SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_##report, \
    id, "scene_object_add_" id, label, tooltip, prefix, HENKA_UI_ICON_##icon, \
    SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_##action, cube, SANDBOX3D_SCENE_MODULE_NONE, false}

static const sandbox3d_scene_palette_item g_items[] = {
    {SANDBOX3D_SCENE_PALETTE_GEOMETRY, SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_ADD_CUBE,
        "add_cube", "scene_object_add_cube", "Cube", "Add Cube", "box",
        HENKA_UI_ICON_CUBE, SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_BOX, true, SANDBOX3D_SCENE_MODULE_NONE, false},
    ITEM(GEOMETRY,CYLINDER,"cylinder","Cylinder","Add Cylinder","cylinder",CYLINDER,CYLINDER,false),
    ITEM(GEOMETRY,CONE,"cone","Cone","Add Cone","cone",CONE,CONE,false),
    ITEM(GEOMETRY,UV_SPHERE,"uv_sphere","UV Sphere","Add UV Sphere","uv_sphere",UV_SPHERE,UV_SPHERE,false),
    ITEM(GEOMETRY,QUAD_SPHERE,"quad_sphere","Quad Sphere","Add Quad Sphere","quad_sphere",QUAD_SPHERE,QUAD_SPHERE,false),
    ITEM(GEOMETRY,GRID,"grid","Grid","Add Grid","grid",GRID,GRID,false),
    ITEM(FORMS,TUBE,"tube","Tube","Add Tube","tube",TUBE,TUBE,false),
    ITEM(FORMS,TORUS,"torus","Torus","Add Torus","torus",TORUS,TORUS,false),
    ITEM(FORMS,CAPSULE,"capsule","Capsule","Add Capsule","capsule",CAPSULE,CAPSULE,false),
    ITEM(ENVIRONMENT,TREE,"tree","Tree","Add Tree","tree",TREE,TREE,false),
    ITEM(ENVIRONMENT,GRASS,"grass","Grass","Add Grass","grass",GRASS,GRASS,false),
    ITEM(FORMS,VESSEL,"vessel","Vessel","Add Vessel","vessel",VESSEL,VESSEL,false),
    {SANDBOX3D_SCENE_PALETTE_ARCHITECTURE, SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_STAIRS,
        "stairs","scene_object_add_stairs","Stairs","Configure editable stairs","stairs",
        HENKA_UI_ICON_BUILD,SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_STAIRS,false,SANDBOX3D_SCENE_MODULE_STAIRS,false},
    {SANDBOX3D_SCENE_PALETTE_ARCHITECTURE, SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_WALL,
        "wall","scene_object_add_wall","Wall","Configure solid editable wall","wall",
        HENKA_UI_ICON_CUBE,SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_WALL,false,SANDBOX3D_SCENE_MODULE_WALL,false},
    {SANDBOX3D_SCENE_PALETTE_ARCHITECTURE, SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_DOORWAY,
        "doorway","scene_object_add_doorway","Doorway","Configure wall with doorway","wall",
        HENKA_UI_ICON_BUILD,SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_WALL,false,SANDBOX3D_SCENE_MODULE_DOORWAY,false},
    {SANDBOX3D_SCENE_PALETTE_ARCHITECTURE, SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_WINDOW,
        "window","scene_object_add_window","Window","Configure wall with window opening","wall",
        HENKA_UI_ICON_GRID,SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_WALL,false,SANDBOX3D_SCENE_MODULE_WINDOW,false},
    {SANDBOX3D_SCENE_PALETTE_FORMS, SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_SWEEP,
        "sweep","scene_object_add_sweep","Sweep","Edit contour and path, then sweep","sweep",
        HENKA_UI_ICON_TUBE,SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_SWEEP,false,SANDBOX3D_SCENE_MODULE_SWEEP,false},
    {SANDBOX3D_SCENE_PALETTE_ENVIRONMENT, SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_CURBSIDE,
        "curbside","scene_object_add_curbside","Curbside","Configure road, curb and sidewalk","curbside",
        HENKA_UI_ICON_GRID,SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_CURBSIDE,false,SANDBOX3D_SCENE_MODULE_CURBSIDE,false},
    {SANDBOX3D_SCENE_PALETTE_GAMEPLAY, SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_AUDIO_EMITTER,
        "audio_emitter","scene_object_add_audio_emitter","Audio Emitter","Add spatial audio emitter",NULL,
        HENKA_UI_ICON_PLAY,SANDBOX3D_AUTHORING_ASSET_UI_ACTION_NEW_ASSET,false,SANDBOX3D_SCENE_MODULE_NONE,true}
};
#undef ITEM

_Static_assert(sizeof(g_items) / sizeof(g_items[0]) == SANDBOX3D_SCENE_PALETTE_ITEM_COUNT, "Palette descriptor count");
_Static_assert(sizeof(g_categories) / sizeof(g_categories[0]) == SANDBOX3D_SCENE_PALETTE_CATEGORY_COUNT, "Palette category count");

const sandbox3d_scene_palette_item* sandbox3d_scene_palette_items(void) { return g_items; }
const sandbox3d_scene_palette_category_desc* sandbox3d_scene_palette_categories(void) { return g_categories; }

size_t sandbox3d_scene_palette_category_count(sandbox3d_scene_palette_category category)
{
    size_t count = 0U;
    for (size_t i = 0U; i < SANDBOX3D_SCENE_PALETTE_ITEM_COUNT; ++i)
        if (g_items[i].category == category) ++count;
    return count;
}

sandbox3d_scene_palette_category sandbox3d_scene_palette_resolve_category(
    sandbox3d_scene_palette_category requested)
{
    if (sandbox3d_scene_palette_category_count(requested) != 0U)
        return requested;
    for (size_t i = 0U; i < SANDBOX3D_SCENE_PALETTE_CATEGORY_COUNT; ++i)
        if (sandbox3d_scene_palette_category_count((sandbox3d_scene_palette_category)i) != 0U)
            return (sandbox3d_scene_palette_category)i;
    return SANDBOX3D_SCENE_PALETTE_GEOMETRY;
}

henka_result sandbox3d_scene_palette_header_layout(const henka_ui_context* ui,
    henka_ui_rect viewport, float scroll_offset, sandbox3d_scene_palette_header* out_header)
{
    sandbox3d_scene_palette_header candidate = {0};
    const char* labels[SANDBOX3D_SCENE_PALETTE_CATEGORY_COUNT];
    size_t ids[SANDBOX3D_SCENE_PALETTE_CATEGORY_COUNT];
    henka_ui_rect buttons[SANDBOX3D_SCENE_PALETTE_CATEGORY_COUNT];
    size_t count = 0U, rows = 0U;
    int text_width, text_height;
    const float gap = 4.0f;
    if (!ui || !out_header || !isfinite(scroll_offset) || scroll_offset < 0.0f ||
        !isfinite(viewport.height) || viewport.height <= 0.0f ||
        henka_ui_measure_text_for_context(ui, "M", 1.0f, &text_width, &text_height) != HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const float row_height = fmaxf(26.0f, (float)text_height + 10.0f);
    for (size_t i = 0U; i < SANDBOX3D_SCENE_PALETTE_CATEGORY_COUNT; ++i)
        if (sandbox3d_scene_palette_category_count((sandbox3d_scene_palette_category)i))
        {
            ids[count] = i;
            labels[count++] = g_categories[i].label;
        }
    /* The measurement viewport may span scrollable rows, not the visible
     * aperture. Use exactly the representable category count as its height. */
    const henka_result result = sandbox3d_editor_layout_text_control_grid_for_context(
        ui, (henka_ui_rect){viewport.x, viewport.y, viewport.width, count * (row_height + gap)},
        labels, count, 1.0f, 44.0f, 13.0f, gap, row_height, gap,
        buttons, SANDBOX3D_SCENE_PALETTE_CATEGORY_COUNT, &rows);
    if (result != HENKA_SUCCESS) return result;
    candidate.height = (float)rows * (row_height + gap);
    candidate.actions_viewport = viewport;
    const bool sticky = viewport.height >= candidate.height + 48.0f;
    if (sticky)
    {
        candidate.actions_viewport.y += candidate.height;
        candidate.actions_viewport.height -= candidate.height;
    }
    else
        candidate.scroll_prefix_height = candidate.height;
    for (size_t i = 0U; i < count; ++i)
    {
        candidate.category_rects[ids[i]] = buttons[i];
        if (!sticky) candidate.category_rects[ids[i]].y -= scroll_offset;
    }
    *out_header = candidate;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_palette_tile_layout(const henka_ui_context* ui,
    henka_ui_rect viewport, sandbox3d_scene_palette_category category,
    henka_ui_rect out_tiles[SANDBOX3D_SCENE_PALETTE_ITEM_COUNT], float* out_height)
{
    const char* labels[SANDBOX3D_SCENE_PALETTE_ITEM_COUNT];
    size_t indexes[SANDBOX3D_SCENE_PALETTE_ITEM_COUNT], count = 0U;
    henka_ui_rect ordered[SANDBOX3D_SCENE_PALETTE_ITEM_COUNT];
    henka_ui_rect candidate[SANDBOX3D_SCENE_PALETTE_ITEM_COUNT] = {0};
    float height;
    if (!out_tiles || !out_height) return HENKA_ERROR_INVALID_ARGUMENT;
    category = sandbox3d_scene_palette_resolve_category(category);
    /* Use the complete real descriptor inventory for a common column
     * width, even when a category contains fewer than one row. Publish
     * geometry only for the active category, in its original item order. */
    for (size_t i = 0U; i < SANDBOX3D_SCENE_PALETTE_ITEM_COUNT; ++i)
    {
        labels[i] = g_items[i].label;
        if (g_items[i].category == category)
            indexes[count++] = i;
    }
    const henka_result result = sandbox3d_editor_layout_scene_primitive_palette(
        ui, viewport, labels, SANDBOX3D_SCENE_PALETTE_ITEM_COUNT, ordered,
        SANDBOX3D_SCENE_PALETTE_ITEM_COUNT, &height);
    if (result != HENKA_SUCCESS) return result;
    for (size_t i = 0U; i < count; ++i) candidate[indexes[i]] = ordered[i];
    height = ordered[count - 1U].y + ordered[count - 1U].height + 6.0f - viewport.y;
    memcpy(out_tiles, candidate, sizeof(candidate));
    *out_height = height;
    return HENKA_SUCCESS;
}

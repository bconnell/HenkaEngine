#ifndef SANDBOX3D_SCENE_OBJECT_PALETTE_H
#define SANDBOX3D_SCENE_OBJECT_PALETTE_H

#include <henka/ui.h>
#include <henka/ui_icons.h>
#include "authoring_asset_ui.h"
#include "scene_module_form.h"

/* Ordered descriptors are the only palette inventory. Empty categories are
 * never projected into the UI; later families add an actual admitted action. */
typedef enum sandbox3d_scene_palette_category
{
    SANDBOX3D_SCENE_PALETTE_GEOMETRY = 0,
    SANDBOX3D_SCENE_PALETTE_FORMS,
    SANDBOX3D_SCENE_PALETTE_ARCHITECTURE,
    SANDBOX3D_SCENE_PALETTE_ENVIRONMENT,
    SANDBOX3D_SCENE_PALETTE_GAMEPLAY,
    SANDBOX3D_SCENE_PALETTE_CATEGORY_COUNT
} sandbox3d_scene_palette_category;

typedef enum sandbox3d_scene_objects_control_report_index
{
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_ADD_CUBE = 0,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_CYLINDER,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_CONE,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_UV_SPHERE,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_QUAD_SPHERE,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_ASSET_NAME,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_NEW_ASSET,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_OPEN_ASSET,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_SAVE_ASSET,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_CLOSE_ASSET,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_GRID,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_TUBE,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_TORUS,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_CAPSULE,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_TREE,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_GRASS,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_VESSEL,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_STAIRS,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_WALL,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_DOORWAY,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_WINDOW,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_SWEEP,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_CURBSIDE,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_AUDIO_EMITTER,
    SANDBOX3D_SCENE_OBJECTS_CONTROL_REPORT_COUNT
} sandbox3d_scene_objects_control_report_index;

typedef struct sandbox3d_scene_palette_item
{
    sandbox3d_scene_palette_category category;
    sandbox3d_scene_objects_control_report_index report_index;
    const char* report_id;
    const char* control_id;
    const char* label;
    const char* tooltip;
    const char* part_prefix;
    henka_ui_icon icon;
    sandbox3d_authoring_asset_ui_action primitive_action;
    bool product_cube_path;
    sandbox3d_scene_module_kind module_kind;
    bool audio_emitter;
} sandbox3d_scene_palette_item;

enum { SANDBOX3D_SCENE_PALETTE_ITEM_COUNT = 19 };

typedef struct sandbox3d_scene_palette_category_desc
{
    const char* control_id;
    const char* report_id;
    const char* label;
} sandbox3d_scene_palette_category_desc;

typedef struct sandbox3d_scene_palette_header
{
    henka_ui_rect category_rects[SANDBOX3D_SCENE_PALETTE_CATEGORY_COUNT];
    henka_ui_rect actions_viewport;
    float height;
    float scroll_prefix_height;
} sandbox3d_scene_palette_header;

const sandbox3d_scene_palette_item* sandbox3d_scene_palette_items(void);
const sandbox3d_scene_palette_category_desc* sandbox3d_scene_palette_categories(void);
size_t sandbox3d_scene_palette_category_count(sandbox3d_scene_palette_category category);
sandbox3d_scene_palette_category sandbox3d_scene_palette_resolve_category(
    sandbox3d_scene_palette_category requested);

/* Header stays above scrollable content whenever a full tile can still
 * fit; at truly tiny dock sizes it becomes a scrollable first row. */
henka_result sandbox3d_scene_palette_header_layout(const henka_ui_context* ui,
    henka_ui_rect full_viewport, float scroll_offset, sandbox3d_scene_palette_header* out_header);

/* Non-active items have zero rectangles, active items retain descriptor order.
 * Both layouts publish atomically and use the existing measured tile layout. */
henka_result sandbox3d_scene_palette_tile_layout(const henka_ui_context* ui,
    henka_ui_rect viewport, sandbox3d_scene_palette_category category,
    henka_ui_rect out_tiles[SANDBOX3D_SCENE_PALETTE_ITEM_COUNT], float* out_height);

#endif

#ifndef SANDBOX3D_SCENE_MODULE_FORM_H
#define SANDBOX3D_SCENE_MODULE_FORM_H

#include "authoring_asset_document.h"

typedef enum sandbox3d_scene_module_kind
{
    SANDBOX3D_SCENE_MODULE_NONE = 0,
    SANDBOX3D_SCENE_MODULE_STAIRS,
    SANDBOX3D_SCENE_MODULE_WALL,
    SANDBOX3D_SCENE_MODULE_DOORWAY,
    SANDBOX3D_SCENE_MODULE_WINDOW,
    SANDBOX3D_SCENE_MODULE_CURBSIDE,
    SANDBOX3D_SCENE_MODULE_SWEEP
} sandbox3d_scene_module_kind;

enum { SANDBOX3D_MODULE_FIELD_COUNT = 7, SANDBOX3D_MODULE_TEXT_CAPACITY = 32 };

typedef struct sandbox3d_scene_module_field
{
    const char* id;
    const char* label;
    const char* initial;
} sandbox3d_scene_module_field;

typedef struct sandbox3d_scene_module_form
{
    sandbox3d_scene_module_kind kind;
    char values[SANDBOX3D_MODULE_FIELD_COUNT][SANDBOX3D_MODULE_TEXT_CAPACITY];
    henka_vec2* profile;
    size_t profile_count, profile_index;
    henka_vec3* path;
    size_t path_count, path_index;
    bool editing_path, capped, smooth;
    char point[3][SANDBOX3D_MODULE_TEXT_CAPACITY];
} sandbox3d_scene_module_form;

const char* sandbox3d_scene_module_name(sandbox3d_scene_module_kind kind);
const sandbox3d_scene_module_field* sandbox3d_scene_module_fields(
    sandbox3d_scene_module_kind kind, size_t* count);
bool sandbox3d_scene_module_begin(sandbox3d_scene_module_form* form, sandbox3d_scene_module_kind kind);
void sandbox3d_scene_module_close(sandbox3d_scene_module_form* form);
bool sandbox3d_scene_module_stairs(const sandbox3d_scene_module_form* form, henka_authoring_stairs_desc* out);
bool sandbox3d_scene_module_wall(const sandbox3d_scene_module_form* form, henka_authoring_wall_desc* out);
bool sandbox3d_scene_module_curbside(const sandbox3d_scene_module_form* form, henka_authoring_curbside_desc* out);
bool sandbox3d_scene_module_sweep(sandbox3d_scene_module_form* form, uint64_t bytes, sandbox3d_authoring_sweep_desc* out);
/* All point edits update the draft only. Invalid point text leaves the
 * arrays and selected point untouched; each allocation is checked. */
bool sandbox3d_scene_module_store_point(sandbox3d_scene_module_form* form);
bool sandbox3d_scene_module_switch_points(sandbox3d_scene_module_form* form, bool editing_path);
bool sandbox3d_scene_module_move_point(sandbox3d_scene_module_form* form, int direction);
bool sandbox3d_scene_module_add_point(sandbox3d_scene_module_form* form);
bool sandbox3d_scene_module_remove_point(sandbox3d_scene_module_form* form);

#endif

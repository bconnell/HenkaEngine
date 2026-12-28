#ifndef SANDBOX3D_MODELING_SELECTION_SCENE_H
#define SANDBOX3D_MODELING_SELECTION_SCENE_H

#include <stdbool.h>
#include <stddef.h>

#include <henka/camera.h>
#include <henka/core.h>
#include <henka/scene.h>
#include <henka/workspace.h>

#include "modeling_selection.h"
#include "object_authoring_tools.h"

/* Projects source-authoritative components, applies the documented
 * front-facing and occlusion policy, and commits one atomic selection. */
henka_result sandbox3d_modeling_selection_apply_scene(
    const sandbox3d_modeling_selection_session* session,
    bool xray_enabled,
    const henka_camera* camera,
    henka_scene* scene,
    henka_viewport viewport,
    sandbox3d_authoring_object* object,
    size_t* out_selected_count);

henka_result sandbox3d_modeling_selection_apply_scene_excluding(
    const sandbox3d_modeling_selection_session* session, bool xray_enabled,
    const henka_camera* camera, henka_scene* scene, henka_viewport viewport,
    sandbox3d_authoring_object* object, henka_entity excluded, size_t* out_selected_count);
/* Read-only visibility query shared by pointer hover and click. */
henka_result sandbox3d_modeling_selection_find_visible_component(
    henka_scene* scene,const henka_camera* camera,sandbox3d_authoring_object* object,
    henka_entity excluded,henka_ray ray,float maximum_distance,bool xray_enabled,uint32_t* out_id);
henka_result sandbox3d_modeling_selection_pick_visible_component(
    henka_scene* scene,const henka_camera* camera,sandbox3d_authoring_object* object,
    henka_entity excluded,henka_ray ray,float maximum_distance,bool xray_enabled,bool additive);

/* Actual viewport queries use logical content coordinates (the same units
 * as the visible topology overlay), independent of DPI and camera zoom.
 * The raw ray API above intentionally retains world-space compatibility. */
henka_result sandbox3d_modeling_selection_find_visible_component_at_screen(
    henka_scene* scene,const henka_camera* camera,henka_viewport viewport,henka_vec2 pointer,
    sandbox3d_authoring_object* object,henka_entity excluded,float interaction_scale,
    bool xray_enabled,uint32_t* out_id);
henka_result sandbox3d_modeling_selection_pick_visible_component_at_screen(
    henka_scene* scene,const henka_camera* camera,henka_viewport viewport,henka_vec2 pointer,
    sandbox3d_authoring_object* object,henka_entity excluded,float interaction_scale,
    bool xray_enabled,bool additive);

/* Project an authored point or edge within the camera clip volume.
 * Segments are additionally clipped to the logical viewport, returning
 * actual visible endpoints for shared drawing/input semantics. */
bool sandbox3d_modeling_selection_project_point(const henka_camera* camera,henka_viewport viewport,
    henka_vec3 world,henka_vec2* out_screen);
bool sandbox3d_modeling_selection_project_edge(const henka_camera* camera,henka_viewport viewport,
    henka_vec3 first,henka_vec3 second,henka_vec2* out_first,henka_vec2* out_second);

/* A convex triangle clipped by the two depth and four viewport planes can
 * gain at most six vertices. This bound follows the clipping geometry. */
#define SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES 9U
size_t sandbox3d_modeling_selection_project_triangle(const henka_camera* camera,henka_viewport viewport,
    henka_vec3 first,henka_vec3 second,henka_vec3 third,
    henka_vec2 out_points[SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES]);

#endif

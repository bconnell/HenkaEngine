#ifndef SANDBOX3D_CAMERA_TOOLS_H
#define SANDBOX3D_CAMERA_TOOLS_H

#include <stdbool.h>

#include <henka/camera.h>
#include <henka/core.h>
#include <henka/ui.h>
#include <henka/scene.h>

/*
 * Resolve a stable automatic framing subject.
 *
 * A valid visible preferred entity wins only when it is ordinary scene
 * content. Helper and transform-locked foundation entities are deliberately
 * excluded from automatic framing so a large ground/foundation does not
 * destroy useful editor composition.
 *
 * Explicit Frame Selected remains a separate caller workflow and is not
 * restricted by this policy.
 */
bool sandbox3d_camera_resolve_focus_bounds(
    const henka_scene* scene,
    henka_entity preferred_entity,
    const henka_bounds* preferred_bounds,
    henka_bounds* out_bounds);

/*
 * Transactionally apply a camera preset and frame the supplied bounds using
 * the preset orientation. The camera is unchanged on failure.
 */
bool sandbox3d_camera_apply_framed_preset(
    henka_camera* camera,
    henka_camera_preset preset,
    henka_bounds bounds);

/* Fit the selected logical bounds into an unobstructed editor aperture
 * while retaining their exact center as the optical/navigation pivot.
 * The optional overlay bounds (e.g. compass) are in the same logical
 * coordinates. Projection settings remain authoritative and unchanged
 * except for the framed orthographic height and necessary far plane.
 * Invalid or impossible apertures leave the camera unchanged. */
bool sandbox3d_camera_frame_bounds_in_aperture(henka_camera* camera,
    henka_bounds bounds, henka_viewport viewport, henka_viewport usable,
    const henka_ui_rect* overlay);

/*
 * Apply a signed, magnitude-sensitive zoom toward a stable target.
 * Negative values zoom in, positive values zoom out, and one unit preserves
 * the established Sandbox wheel-notch rates away from the near/far
 * transition. Same-direction fractional steps compose independently of
 * frame partitioning below the per-frame burst bound. The camera is
 * unchanged when the input or resulting candidate is invalid.
 */
bool sandbox3d_camera_apply_zoom_delta(
    henka_camera* camera,
    henka_vec3 target,
    float direction_scale);

/* Scene View focus is an explicit click, not a device heuristic. Pointer
 * hover still works; an interactive dock/overlay always owns its input. */
typedef enum sandbox3d_scroll_action
{
    SANDBOX3D_SCROLL_ACTION_NONE = 0,
    SANDBOX3D_SCROLL_ACTION_ZOOM,
    SANDBOX3D_SCROLL_ACTION_ORBIT,
    SANDBOX3D_SCROLL_ACTION_PAN
} sandbox3d_scroll_action;

typedef struct sandbox3d_scroll_policy
{
    bool viewport_focused;
    bool pointer_in_viewport;
    bool ui_owns_pointer;
    bool blocked;
    bool focused_scroll_zoom;
    bool ctrl;
    bool alt;
    bool shift;
    bool orbit_tool;
    bool pan_tool;
} sandbox3d_scroll_policy;

bool sandbox3d_camera_update_scroll_focus(bool viewport_focused,
    bool window_focused, bool viewport_available, bool click_pressed,
    bool pointer_in_viewport, bool ui_owns_pointer);
sandbox3d_scroll_action sandbox3d_camera_resolve_scroll_action(
    sandbox3d_scroll_policy policy, henka_vec2 steps);

henka_vec3 sandbox3d_camera_navigation_target(const henka_bounds* face_bounds,
    const henka_bounds* selected_bounds, const henka_vec3* remembered_target,
    henka_vec3 default_target);

/* Wheel input from a mouse or touchpad is in fractional logical steps.
 * The editor selects an explicit camera action before calling this helper. */
typedef enum sandbox3d_scroll_navigation
{
    SANDBOX3D_SCROLL_NAVIGATION_ORBIT = 0,
    SANDBOX3D_SCROLL_NAVIGATION_PAN
} sandbox3d_scroll_navigation;

/* A wheel step represents 48 logical pixels, matching panel scroll.
 * Orbit uses the active camera sensitivity; pan uses projection scale.
 * Invalid or zero input preserves both camera and target. */
bool sandbox3d_camera_apply_scroll_navigation(henka_camera* camera,
    henka_vec3* target, sandbox3d_scroll_navigation mode, henka_vec2 steps,
    float orbit_sensitivity, float viewport_height);

#endif

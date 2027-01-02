#ifndef SANDBOX3D_CAMERA_TOOLS_H
#define SANDBOX3D_CAMERA_TOOLS_H

#include <stdbool.h>

#include <henka/camera.h>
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

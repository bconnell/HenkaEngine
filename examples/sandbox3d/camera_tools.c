#include "camera_tools.h"

#include <float.h>
#include <math.h>
#include <stddef.h>

static bool sandbox3d_camera_bounds_are_valid(
    henka_bounds bounds)
{
    return
        isfinite(bounds.center.x) &&
        isfinite(bounds.center.y) &&
        isfinite(bounds.center.z) &&
        isfinite(bounds.extents.x) &&
        isfinite(bounds.extents.y) &&
        isfinite(bounds.extents.z) &&
        bounds.extents.x >= 0.0f &&
        bounds.extents.y >= 0.0f &&
        bounds.extents.z >= 0.0f;
}

static bool sandbox3d_camera_entity_is_automatic_content(
    const henka_scene* scene,
    henka_entity entity)
{
    if (scene == NULL ||
        entity == HENKA_INVALID_ENTITY ||
        !henka_scene_is_entity_valid(scene, entity) ||
        !henka_scene_is_entity_visible(scene, entity) ||
        henka_scene_is_entity_helper(scene, entity) ||
        henka_scene_is_entity_transform_locked(scene, entity))
    {
        return false;
    }

    return true;
}

static bool sandbox3d_camera_accumulate_bounds(
    henka_bounds bounds,
    bool* in_out_has_bounds,
    double minimum[3],
    double maximum[3])
{
    double candidate_minimum[3];
    double candidate_maximum[3];
    size_t axis;

    if (in_out_has_bounds == NULL ||
        minimum == NULL ||
        maximum == NULL ||
        !sandbox3d_camera_bounds_are_valid(bounds))
    {
        return false;
    }

    candidate_minimum[0] =
        (double)bounds.center.x - (double)bounds.extents.x;
    candidate_minimum[1] =
        (double)bounds.center.y - (double)bounds.extents.y;
    candidate_minimum[2] =
        (double)bounds.center.z - (double)bounds.extents.z;

    candidate_maximum[0] =
        (double)bounds.center.x + (double)bounds.extents.x;
    candidate_maximum[1] =
        (double)bounds.center.y + (double)bounds.extents.y;
    candidate_maximum[2] =
        (double)bounds.center.z + (double)bounds.extents.z;

    for (axis = 0U; axis < 3U; ++axis)
    {
        if (!isfinite(candidate_minimum[axis]) ||
            !isfinite(candidate_maximum[axis]) ||
            candidate_minimum[axis] > candidate_maximum[axis])
        {
            return false;
        }
    }

    if (!*in_out_has_bounds)
    {
        for (axis = 0U; axis < 3U; ++axis)
        {
            minimum[axis] = candidate_minimum[axis];
            maximum[axis] = candidate_maximum[axis];
        }

        *in_out_has_bounds = true;
        return true;
    }

    for (axis = 0U; axis < 3U; ++axis)
    {
        if (candidate_minimum[axis] < minimum[axis])
        {
            minimum[axis] = candidate_minimum[axis];
        }

        if (candidate_maximum[axis] > maximum[axis])
        {
            maximum[axis] = candidate_maximum[axis];
        }
    }

    return true;
}

static bool sandbox3d_camera_finish_bounds(
    const double minimum[3],
    const double maximum[3],
    henka_bounds* out_bounds)
{
    double center[3];
    double extents[3];
    size_t axis;

    if (minimum == NULL ||
        maximum == NULL ||
        out_bounds == NULL)
    {
        return false;
    }

    for (axis = 0U; axis < 3U; ++axis)
    {
        center[axis] =
            minimum[axis] +
            (maximum[axis] - minimum[axis]) * 0.5;

        extents[axis] =
            (maximum[axis] - minimum[axis]) * 0.5;

        if (!isfinite(center[axis]) ||
            !isfinite(extents[axis]) ||
            fabs(center[axis]) > (double)FLT_MAX ||
            extents[axis] > (double)FLT_MAX ||
            extents[axis] < 0.0)
        {
            return false;
        }
    }

    out_bounds->center =
        (henka_vec3){
            (float)center[0],
            (float)center[1],
            (float)center[2]};

    out_bounds->extents =
        (henka_vec3){
            (float)extents[0],
            (float)extents[1],
            (float)extents[2]};

    return sandbox3d_camera_bounds_are_valid(*out_bounds);
}

bool sandbox3d_camera_resolve_focus_bounds(
    const henka_scene* scene,
    henka_entity preferred_entity,
    const henka_bounds* preferred_bounds,
    henka_bounds* out_bounds)
{
    bool has_bounds;
    double minimum[3];
    double maximum[3];
    size_t entity_count;
    size_t index;

    if (scene == NULL || out_bounds == NULL)
    {
        return false;
    }

    *out_bounds =
        (henka_bounds){
            {0.0f, 0.0f, 0.0f},
            {0.0f, 0.0f, 0.0f}};

    if (preferred_bounds != NULL &&
        sandbox3d_camera_entity_is_automatic_content(
            scene,
            preferred_entity) &&
        sandbox3d_camera_bounds_are_valid(*preferred_bounds))
    {
        *out_bounds = *preferred_bounds;
        return true;
    }

    has_bounds = false;
    minimum[0] = 0.0;
    minimum[1] = 0.0;
    minimum[2] = 0.0;
    maximum[0] = 0.0;
    maximum[1] = 0.0;
    maximum[2] = 0.0;

    entity_count = henka_scene_get_entity_count(scene);

    for (index = 0U; index < entity_count; ++index)
    {
        henka_bounds bounds;
        const henka_entity entity =
            henka_scene_get_entity_at_index(scene, index);

        if (!sandbox3d_camera_entity_is_automatic_content(
                scene,
                entity))
        {
            continue;
        }

        if (henka_scene_get_entity_world_bounds(
                scene,
                entity,
                &bounds) != HENKA_SUCCESS)
        {
            continue;
        }

        (void)sandbox3d_camera_accumulate_bounds(
            bounds,
            &has_bounds,
            minimum,
            maximum);
    }

    if (!has_bounds)
    {
        return false;
    }

    return sandbox3d_camera_finish_bounds(
        minimum,
        maximum,
        out_bounds);
}

bool sandbox3d_camera_apply_framed_preset(
    henka_camera* camera,
    henka_camera_preset preset,
    henka_bounds bounds)
{
    henka_camera candidate;

    if (camera == NULL ||
        !henka_camera_is_valid(camera) ||
        !sandbox3d_camera_bounds_are_valid(bounds))
    {
        return false;
    }

    candidate = *camera;

    if (henka_camera_apply_preset(
            &candidate,
            preset,
            bounds.center) != HENKA_SUCCESS)
    {
        return false;
    }

    if (!henka_camera_frame_bounds(
            &candidate,
            bounds,
            candidate.yaw_radians,
            candidate.pitch_radians))
    {
        return false;
    }

    if (!henka_camera_is_valid(&candidate))
    {
        return false;
    }

    *camera = candidate;
    return true;
}

typedef struct sandbox3d_camera_aperture
{
    double left, top, right, bottom;
} sandbox3d_camera_aperture;

static bool sandbox3d_camera_aperture_valid(sandbox3d_camera_aperture r)
{
    return isfinite(r.left) && isfinite(r.top) && isfinite(r.right) && isfinite(r.bottom) &&
        r.left < r.right && r.top < r.bottom;
}

static bool sandbox3d_camera_aperture_overlaps(sandbox3d_camera_aperture a,
    sandbox3d_camera_aperture b)
{
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

static bool sandbox3d_camera_project_bounds_rect(const henka_camera* camera,
    henka_bounds bounds, henka_viewport viewport, sandbox3d_camera_aperture* out)
{
    sandbox3d_camera_aperture projected = {DBL_MAX, DBL_MAX, -DBL_MAX, -DBL_MAX};
    for (size_t i=0U;i<8U;++i)
    {
        const double x=(double)bounds.center.x + ((i&1U)?bounds.extents.x:-bounds.extents.x);
        const double y=(double)bounds.center.y + ((i&2U)?bounds.extents.y:-bounds.extents.y);
        const double z=(double)bounds.center.z + ((i&4U)?bounds.extents.z:-bounds.extents.z);
        if (fabs(x)>FLT_MAX || fabs(y)>FLT_MAX || fabs(z)>FLT_MAX) return false;
        henka_vec2 screen;
        float depth;
        if (henka_camera_world_to_screen(camera,viewport.width,viewport.height,
            (henka_vec3){(float)x,(float)y,(float)z},&screen,&depth)!=HENKA_SUCCESS ||
            !isfinite(screen.x)||!isfinite(screen.y))return false;
        const double sx=(double)viewport.x+screen.x,sy=(double)viewport.y+screen.y;
        projected.left=fmin(projected.left,sx);projected.right=fmax(projected.right,sx);
        projected.top=fmin(projected.top,sy);projected.bottom=fmax(projected.bottom,sy);
    }
    *out=projected;
    return true;
}

/* Exact corner constraints avoid the independent half-depth and
 * half-height maxima overestimating the distance of an oblique box. The
 * Native framing uses a 15% composition margin. An 18% margin here
 * leaves a little extra space for the first explicitly selected face
 * orbit, without using the much looser independent extent maxima. */
static void sandbox3d_camera_tighten_perspective_aperture(henka_camera* camera,
    henka_bounds bounds,double horizontal,double vertical)
{
    if(camera->projection_mode!=HENKA_CAMERA_PROJECTION_PERSPECTIVE)return;
    const double tangent=tan((double)camera->field_of_view_radians*.5);
    const double hlimit=tangent*(double)camera->aspect_ratio*horizontal/1.18;
    const double vlimit=tangent*vertical/1.18;
    if(!isfinite(hlimit)||!isfinite(vlimit)||hlimit<=0.0||vlimit<=0.0)return;
    const henka_vec3 forward=henka_camera_get_forward(camera);
    const henka_vec3 right=henka_camera_get_right(camera);
    const henka_vec3 up=henka_camera_get_up(camera);
    double distance=0.0;
    for(size_t i=0U;i<8U;++i)
    {
        const double x=(i&1U)?bounds.extents.x:-bounds.extents.x;
        const double y=(i&2U)?bounds.extents.y:-bounds.extents.y;
        const double z=(i&4U)?bounds.extents.z:-bounds.extents.z;
        const double forward_offset=x*forward.x+y*forward.y+z*forward.z;
        const double right_offset=x*right.x+y*right.y+z*right.z;
        const double up_offset=x*up.x+y*up.y+z*up.z;
        distance=fmax(distance,fabs(right_offset)/hlimit-forward_offset);
        distance=fmax(distance,fabs(up_offset)/vlimit-forward_offset);
        distance=fmax(distance,(double)camera->near_plane+.75-forward_offset);
    }
    const double x=(double)bounds.center.x-distance*forward.x;
    const double y=(double)bounds.center.y-distance*forward.y;
    const double z=(double)bounds.center.z-distance*forward.z;
    const double dx=(double)camera->position.x-bounds.center.x;
    const double dy=(double)camera->position.y-bounds.center.y;
    const double dz=(double)camera->position.z-bounds.center.z;
    if(!isfinite(distance)||distance<=0.0||distance*distance>=dx*dx+dy*dy+dz*dz||
        fabs(x)>FLT_MAX||fabs(y)>FLT_MAX||fabs(z)>FLT_MAX)return;
    henka_camera candidate=*camera;
    candidate.position=(henka_vec3){(float)x,(float)y,(float)z};
    if(henka_camera_is_valid(&candidate))*camera=candidate;
}

static bool sandbox3d_camera_consider_aperture(
    const henka_camera* initial,henka_bounds bounds,henka_viewport viewport,
    sandbox3d_camera_aperture candidate_area,const sandbox3d_camera_aperture* overlay,
    henka_camera* best,double* best_score)
{
    const double center_x=(double)viewport.x+(double)viewport.width*.5;
    const double center_y=(double)viewport.y+(double)viewport.height*.5;
    const double horizontal=fmin(center_x-candidate_area.left,candidate_area.right-center_x)/
        ((double)viewport.width*.5);
    const double vertical=fmin(center_y-candidate_area.top,candidate_area.bottom-center_y)/
        ((double)viewport.height*.5);
    if(!sandbox3d_camera_aperture_valid(candidate_area)||horizontal<=0.0||vertical<=0.0 ||
        horizontal>1.0||vertical>1.0)return false;

    henka_camera candidate=*initial;
    const double aspect=(double)initial->aspect_ratio*horizontal/vertical;
    if(!isfinite(aspect)||aspect<=0.0||aspect>FLT_MAX)return false;
    candidate.aspect_ratio=(float)aspect;
    if(candidate.projection_mode==HENKA_CAMERA_PROJECTION_PERSPECTIVE)
    {
        const double fov=2.0*atan(tan((double)initial->field_of_view_radians*.5)*vertical);
        if(!isfinite(fov)||fov<=0.0)return false;
        candidate.field_of_view_radians=(float)fov;
    }
    if(!henka_camera_frame_bounds(&candidate,bounds,initial->yaw_radians,initial->pitch_radians))
        return false;
    if(candidate.projection_mode==HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC)
    {
        const double height=(double)candidate.orthographic_height/vertical;
        if(!isfinite(height)||height>FLT_MAX)return false;
        candidate.orthographic_height=(float)height;
    }
    /* The camera math above uses an equivalent smaller frustum only for
     * solving distance/height. Render against the actual projection. */
    candidate.aspect_ratio=initial->aspect_ratio;
    candidate.field_of_view_radians=initial->field_of_view_radians;
    if(!henka_camera_is_valid(&candidate))return false;
    sandbox3d_camera_tighten_perspective_aperture(&candidate,bounds,horizontal,vertical);
    sandbox3d_camera_aperture screen;
    if(!sandbox3d_camera_project_bounds_rect(&candidate,bounds,viewport,&screen) ||
        screen.left<candidate_area.left-.01 || screen.top<candidate_area.top-.01 ||
        screen.right>candidate_area.right+.01 || screen.bottom>candidate_area.bottom+.01 ||
        (overlay && sandbox3d_camera_aperture_overlaps(screen,*overlay)))return false;
    const double dx=(double)candidate.position.x-bounds.center.x;
    const double dy=(double)candidate.position.y-bounds.center.y;
    const double dz=(double)candidate.position.z-bounds.center.z;
    const double score=candidate.projection_mode==HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC?
        candidate.orthographic_height:dx*dx+dy*dy+dz*dz;
    if(!isfinite(score)||score>=*best_score)return false;
    *best=candidate;*best_score=score;
    return true;
}

bool sandbox3d_camera_frame_bounds_in_aperture(henka_camera* camera,
    henka_bounds bounds,henka_viewport viewport,henka_viewport usable,const henka_ui_rect* overlay)
{
    if(!henka_camera_is_valid(camera)||!sandbox3d_camera_bounds_are_valid(bounds)||
        viewport.width<=0||viewport.height<=0||usable.width<=0||usable.height<=0)return false;
    const sandbox3d_camera_aperture full={viewport.x,viewport.y,
        (double)viewport.x+viewport.width,(double)viewport.y+viewport.height};
    const sandbox3d_camera_aperture safe={usable.x,usable.y,
        (double)usable.x+usable.width,(double)usable.y+usable.height};
    if(safe.left<full.left||safe.top<full.top||safe.right>full.right||safe.bottom>full.bottom)return false;
    sandbox3d_camera_aperture cover={0};
    const sandbox3d_camera_aperture* blocked=NULL;
    if(overlay)
    {
        cover=(sandbox3d_camera_aperture){overlay->x,overlay->y,
            (double)overlay->x+overlay->width,(double)overlay->y+overlay->height};
        if(!sandbox3d_camera_aperture_valid(cover))return false;
        if(sandbox3d_camera_aperture_overlaps(safe,cover))blocked=&cover;
    }
    henka_camera best=*camera;
    double score=DBL_MAX;
    (void)sandbox3d_camera_consider_aperture(camera,bounds,viewport,safe,blocked,&best,&score);
    if(blocked)
    {
        /* Exclude the actual occupied overlay in whichever direction
         * yields the closest successful centered whole-object framing. */
        const sandbox3d_camera_aperture alternatives[]={
            {safe.left,safe.top,fmin(safe.right,cover.left),safe.bottom},
            {fmax(safe.left,cover.right),safe.top,safe.right,safe.bottom},
            {safe.left,safe.top,safe.right,fmin(safe.bottom,cover.top)},
            {safe.left,fmax(safe.top,cover.bottom),safe.right,safe.bottom}};
        for(size_t i=0U;i<sizeof(alternatives)/sizeof(alternatives[0]);++i)
            (void)sandbox3d_camera_consider_aperture(camera,bounds,viewport,alternatives[i],blocked,&best,&score);
    }
    if(score==DBL_MAX)return false;
    *camera=best;return true;
}

/* Integrate the zoom distance over logical wheel steps, rather than applying
 * a linear approximation once per frame. Keep the established 12% far-field
 * and 0.25-unit near-field notch sizes, including continuous transitions
 * across their crossover. This makes same-direction fractional gestures
 * independent of frame/event partitioning below the existing burst bound. */
static double sandbox3d_camera_zoom_perspective_distance(
    double distance, double direction_scale)
{
    const double minimum_distance = 0.5;
    const double near_step = 0.25;
    const double crossover = near_step / 0.12;
    const bool zoom_in = direction_scale < 0.0;
    const double log_factor = log(zoom_in ? 0.88 : 1.12);
    double steps = fabs(direction_scale);

    /* Start from the admissible minimum so a camera already inside the
     * dolly boundary does not jump by a frame-dependent amount on zoom out. */
    distance = fmax(minimum_distance, distance);

    if (zoom_in && distance > crossover)
    {
        const double steps_to_crossover = log(crossover / distance) / log_factor;
        if (steps <= steps_to_crossover)
            return distance * exp(log_factor * steps);
        distance = crossover;
        steps -= steps_to_crossover;
    }
    else if (!zoom_in && distance < crossover)
    {
        const double steps_to_crossover = (crossover - distance) / near_step;
        if (steps <= steps_to_crossover)
            return fmax(minimum_distance, distance + near_step * steps);
        distance = crossover;
        steps -= steps_to_crossover;
    }

    if (zoom_in)
        return fmax(minimum_distance, distance - near_step * steps);
    return distance * exp(log_factor * steps);
}

bool sandbox3d_camera_apply_zoom_delta(
    henka_camera* camera,
    henka_vec3 target,
    float direction_scale)
{
    const float maximum_direction_scale = 8.0f;
    henka_camera candidate;
    float bounded_direction_scale;

    if (camera == NULL ||
        !henka_camera_is_valid(camera) ||
        !isfinite(target.x) ||
        !isfinite(target.y) ||
        !isfinite(target.z) ||
        !isfinite(direction_scale) ||
        direction_scale == 0.0f)
    {
        return false;
    }

    bounded_direction_scale = fmaxf(
        -maximum_direction_scale,
        fminf(maximum_direction_scale, direction_scale));
    candidate = *camera;

    if (candidate.projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC)
    {
        const float zoom_factor = bounded_direction_scale < 0.0f
            ? powf(0.88f, -bounded_direction_scale)
            : powf(1.14f, bounded_direction_scale);

        if (!isfinite(zoom_factor) ||
            henka_camera_zoom_orthographic(
                &candidate,
                zoom_factor,
                0.5f,
                80.0f) != HENKA_SUCCESS)
        {
            return false;
        }
    }
    else if (candidate.projection_mode == HENKA_CAMERA_PROJECTION_PERSPECTIVE)
    {
        const float distance = henka_vec3_length(
            henka_vec3_subtract(target, candidate.position));
        if (!isfinite(distance))
            return false;
        const double starting_distance = distance <= 0.0001f ? 0.5 : (double)distance;
        const double next_distance = sandbox3d_camera_zoom_perspective_distance(
            (double)distance, (double)bounded_direction_scale);
        const double step = next_distance - starting_distance;

        if (!isfinite(step) ||
            fabs(step) > (double)FLT_MAX ||
            !henka_camera_dolly_target(&candidate, target, (float)step, 0.5f))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    if (!henka_camera_is_valid(&candidate))
    {
        return false;
    }

    *camera = candidate;
    return true;
}

bool sandbox3d_camera_update_scroll_focus(bool viewport_focused,
    bool window_focused, bool viewport_available, bool click_pressed,
    bool pointer_in_viewport, bool ui_owns_pointer)
{
    if (!window_focused || !viewport_available)
        return false;
    if (click_pressed)
        return pointer_in_viewport && !ui_owns_pointer;
    return viewport_focused;
}

sandbox3d_scroll_action sandbox3d_camera_resolve_scroll_action(
    sandbox3d_scroll_policy policy, henka_vec2 steps)
{
    if (policy.blocked || policy.ui_owns_pointer ||
        (!policy.pointer_in_viewport && !policy.viewport_focused) ||
        !isfinite(steps.x) || !isfinite(steps.y) ||
        (steps.x == 0.0f && steps.y == 0.0f))
        return SANDBOX3D_SCROLL_ACTION_NONE;

    /* Pinch-emulating Ctrl+wheel always zooms. Explicit modifier/tool
     * actions preserve the established hover and conventional mouse paths. */
    if (policy.ctrl)
        return steps.y != 0.0f ? SANDBOX3D_SCROLL_ACTION_ZOOM : SANDBOX3D_SCROLL_ACTION_NONE;
    if (policy.alt)
        return SANDBOX3D_SCROLL_ACTION_ORBIT;
    if (policy.shift)
        return SANDBOX3D_SCROLL_ACTION_PAN;
    if (policy.orbit_tool)
        return SANDBOX3D_SCROLL_ACTION_ORBIT;
    if (policy.pan_tool)
        return SANDBOX3D_SCROLL_ACTION_PAN;
    if (policy.viewport_focused && !policy.focused_scroll_zoom)
        return SANDBOX3D_SCROLL_ACTION_ORBIT;
    return steps.y != 0.0f ? SANDBOX3D_SCROLL_ACTION_ZOOM : SANDBOX3D_SCROLL_ACTION_NONE;
}

henka_vec3 sandbox3d_camera_navigation_target(const henka_bounds* face_bounds,
    const henka_bounds* selected_bounds, const henka_vec3* remembered_target,
    henka_vec3 default_target)
{
    if (face_bounds != NULL && sandbox3d_camera_bounds_are_valid(*face_bounds))
        return face_bounds->center;
    if (selected_bounds != NULL && sandbox3d_camera_bounds_are_valid(*selected_bounds))
        return selected_bounds->center;
    if (remembered_target != NULL && isfinite(remembered_target->x) &&
        isfinite(remembered_target->y) && isfinite(remembered_target->z))
        return *remembered_target;
    return default_target;
}

bool sandbox3d_camera_apply_scroll_navigation(henka_camera* camera,
    henka_vec3* target, sandbox3d_scroll_navigation mode, henka_vec2 steps,
    float orbit_sensitivity, float viewport_height)
{
    henka_camera candidate;
    henka_vec3 next_target;
    const float logical_pixels_per_step = 48.0f;
    /* Match the existing protective per-frame camera zoom input bound.
     * A finite burst must not cause a discontinuous camera teleport. */
    const float maximum_step = 8.0f;
    if (!henka_camera_is_valid(camera) || target == NULL ||
        !isfinite(target->x) || !isfinite(target->y) || !isfinite(target->z) ||
        !isfinite(steps.x) || !isfinite(steps.y) ||
        (steps.x == 0.0f && steps.y == 0.0f) ||
        !isfinite(orbit_sensitivity) || orbit_sensitivity <= 0.0f ||
        !isfinite(viewport_height) || viewport_height <= 0.0f)
        return false;
    steps.x = fmaxf(-maximum_step, fminf(maximum_step, steps.x));
    steps.y = fmaxf(-maximum_step, fminf(maximum_step, steps.y));
    candidate = *camera;
    next_target = *target;
    if (mode == SANDBOX3D_SCROLL_NAVIGATION_ORBIT)
    {
        if (!henka_camera_orbit_target(&candidate, next_target,
                -steps.x * logical_pixels_per_step * orbit_sensitivity,
                -steps.y * logical_pixels_per_step * orbit_sensitivity))
            return false;
    }
    else if (mode == SANDBOX3D_SCROLL_NAVIGATION_PAN)
    {
        const float distance = henka_vec3_length(henka_vec3_subtract(next_target, candidate.position));
        const float height = candidate.projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC ?
            candidate.orthographic_height :
            2.0f * distance * tanf(candidate.field_of_view_radians * 0.5f);
        const float scale = height * logical_pixels_per_step / viewport_height;
        if (!(scale > 0.0f) || !isfinite(scale) ||
            !henka_camera_pan_target(&candidate, &next_target, -steps.x * scale, steps.y * scale))
            return false;
    }
    else return false;
    if (!henka_camera_is_valid(&candidate)) return false;
    *camera = candidate;
    *target = next_target;
    return true;
}

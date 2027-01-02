#include "test_suite.h"

#include <henka/core.h>
#include <henka/camera.h>
#include <henka/scene.h>

#include <math.h>
#include <string.h>

#include "../examples/sandbox3d/camera_tools.h"

static void sandbox3d_camera_test_zoom_delta(void)
{
    const henka_vec3 target = {0.0f, 0.0f, 0.0f};
    const float orthographic_start = 10.0f;
    henka_camera camera;
    henka_camera unchanged;
    float distance;

    camera = henka_camera_create_orthographic(
        orthographic_start,
        16.0f / 9.0f,
        0.1f,
        1000.0f);
    camera.position = (henka_vec3){0.0f, 0.0f, 10.0f};
    HENKA_TEST_ASSERT(henka_camera_is_valid(&camera));

    HENKA_TEST_ASSERT(
        sandbox3d_camera_apply_zoom_delta(&camera, target, -0.25f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        camera.orthographic_height,
        orthographic_start * powf(0.88f, 0.25f),
        0.0001f);

    camera.orthographic_height = orthographic_start;
    HENKA_TEST_ASSERT(
        sandbox3d_camera_apply_zoom_delta(&camera, target, -1.0f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        camera.orthographic_height,
        orthographic_start * 0.88f,
        0.0001f);

    camera.orthographic_height = orthographic_start;
    HENKA_TEST_ASSERT(
        sandbox3d_camera_apply_zoom_delta(&camera, target, 0.25f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        camera.orthographic_height,
        orthographic_start * powf(1.14f, 0.25f),
        0.0001f);

    camera.orthographic_height = orthographic_start;
    HENKA_TEST_ASSERT(
        sandbox3d_camera_apply_zoom_delta(&camera, target, 1.0f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        camera.orthographic_height,
        orthographic_start * 1.14f,
        0.0001f);

    camera.orthographic_height = orthographic_start;
    HENKA_TEST_ASSERT(
        sandbox3d_camera_apply_zoom_delta(&camera, target, -1024.0f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        camera.orthographic_height,
        orthographic_start * powf(0.88f, 8.0f),
        0.0001f);
    HENKA_TEST_ASSERT(henka_camera_is_valid(&camera));

    unchanged = camera;
    HENKA_TEST_ASSERT(
        !sandbox3d_camera_apply_zoom_delta(&camera, target, 0.0f));
    HENKA_TEST_ASSERT(memcmp(&camera, &unchanged, sizeof(camera)) == 0);
    HENKA_TEST_ASSERT(
        !sandbox3d_camera_apply_zoom_delta(&camera, target, INFINITY));
    HENKA_TEST_ASSERT(memcmp(&camera, &unchanged, sizeof(camera)) == 0);
    HENKA_TEST_ASSERT(
        !sandbox3d_camera_apply_zoom_delta(
            &camera,
            (henka_vec3){NAN, 0.0f, 0.0f},
            -0.25f));
    HENKA_TEST_ASSERT(memcmp(&camera, &unchanged, sizeof(camera)) == 0);

    camera = henka_camera_create_perspective(
        1.0471975512f,
        16.0f / 9.0f,
        0.1f,
        1000.0f);
    camera.position = (henka_vec3){0.0f, 0.0f, 10.0f};
    HENKA_TEST_ASSERT(henka_camera_is_valid(&camera));
    HENKA_TEST_ASSERT(
        sandbox3d_camera_apply_zoom_delta(&camera, target, -0.25f));
    distance = henka_vec3_length(henka_vec3_subtract(target, camera.position));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(distance, 10.0f * powf(0.88f, 0.25f), 0.0001f);
}

/* A touchpad or native pinch may deliver one logical movement in different
 * frame partitions. The resulting camera distance must not depend on that. */
static void sandbox3d_camera_test_zoom_partition(void)
{
    const henka_vec3 target = {0.0f, 0.0f, 0.0f};
    const float starting_distances[] = {10.0f, 2.0f, 2.2f, 0.6f, 0.3f, 0.0f};
    const float directions[] = {-1.0f, 1.0f};
    for (size_t n = 0; n < sizeof(starting_distances) / sizeof(starting_distances[0]); ++n)
    {
        for (size_t d = 0; d < sizeof(directions) / sizeof(directions[0]); ++d)
        {
            henka_camera combined = henka_camera_create_perspective(
                1.0471975512f, 16.0f / 9.0f, 0.1f, 1000.0f);
            combined.position = (henka_vec3){0.0f, 0.0f, starting_distances[n]};
            henka_camera partitioned = combined;
            HENKA_TEST_ASSERT(sandbox3d_camera_apply_zoom_delta(&combined, target, directions[d]));
            for (size_t i = 0; i < 8U; ++i)
                HENKA_TEST_ASSERT(sandbox3d_camera_apply_zoom_delta(&partitioned, target, directions[d] / 8.0f));
            const float combined_distance = henka_vec3_length(henka_vec3_subtract(combined.position, target));
            const float partitioned_distance = henka_vec3_length(henka_vec3_subtract(partitioned.position, target));
            HENKA_TEST_ASSERT_FLOAT_CLOSE(combined_distance, partitioned_distance, 0.0001f);
            HENKA_TEST_ASSERT(combined_distance >= 0.5f);
            if (n == 0U)
                HENKA_TEST_ASSERT_FLOAT_CLOSE(combined_distance,
                    starting_distances[n] * (directions[d] < 0.0f ? 0.88f : 1.12f), 0.0001f);
        }
    }
}

static void sandbox3d_camera_test_set_bounds(
    henka_scene* scene,
    henka_entity entity,
    henka_vec3 center,
    henka_vec3 extents)
{
    const henka_bounds bounds =
    {
        center,
        extents
    };

    HENKA_TEST_ASSERT(
        henka_scene_set_entity_local_bounds(
            scene,
            entity,
            bounds) == HENKA_SUCCESS);
}

static void sandbox3d_camera_test_scroll_navigation(void)
{
    henka_camera camera=henka_camera_create_perspective(1.0471975512f,1.0f,.1f,1000.0f);
    henka_vec3 target={0,0,0};
    camera.position=(henka_vec3){0,0,10};
    const henka_camera original=camera;
    HENKA_TEST_ASSERT(sandbox3d_camera_apply_scroll_navigation(&camera,&target,
        SANDBOX3D_SCROLL_NAVIGATION_ORBIT,(henka_vec2){.25f,-.5f},.003f,600.0f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.yaw_radians-original.yaw_radians,-.036f,.00001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.pitch_radians-original.pitch_radians,.072f,.00001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(camera.position,target)),10,.0001f);
    HENKA_TEST_ASSERT(target.x==0 && target.y==0 && target.z==0);
    const henka_vec3 old_offset=henka_vec3_subtract(camera.position,target);
    HENKA_TEST_ASSERT(sandbox3d_camera_apply_scroll_navigation(&camera,&target,
        SANDBOX3D_SCROLL_NAVIGATION_PAN,(henka_vec2){.25f,.5f},.003f,600.0f));
    const henka_vec3 new_offset=henka_vec3_subtract(camera.position,target);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(old_offset,new_offset)),0,.0001f);
    HENKA_TEST_ASSERT(henka_vec3_length(target)>0.1f);
    henka_camera unchanged=camera;
    henka_vec3 unchanged_target=target;
    HENKA_TEST_ASSERT(!sandbox3d_camera_apply_scroll_navigation(&camera,&target,
        SANDBOX3D_SCROLL_NAVIGATION_ORBIT,(henka_vec2){NAN,1.0f},.003f,600.0f));
    HENKA_TEST_ASSERT(!sandbox3d_camera_apply_scroll_navigation(&camera,&target,
        SANDBOX3D_SCROLL_NAVIGATION_PAN,(henka_vec2){0,0},.003f,600.0f));
    HENKA_TEST_ASSERT(!sandbox3d_camera_apply_scroll_navigation(&camera,&target,
        SANDBOX3D_SCROLL_NAVIGATION_PAN,(henka_vec2){1,1},.003f,0.0f));
    HENKA_TEST_ASSERT(henka_camera_equal(&camera,&unchanged) &&
        memcmp(&target,&unchanged_target,sizeof(target))==0);
    camera=henka_camera_create_orthographic(10.0f,1.0f,.1f,1000.0f);
    camera.position=(henka_vec3){0,0,10};target=(henka_vec3){0};
    HENKA_TEST_ASSERT(sandbox3d_camera_apply_scroll_navigation(&camera,&target,
        SANDBOX3D_SCROLL_NAVIGATION_PAN,(henka_vec2){1,0},.003f,600.0f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(target),.8f,.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.orthographic_height,10,.00001f);
}

static void sandbox3d_camera_test_click_scroll_focus(void)
{
    const henka_vec2 scroll = {0.25f, -0.5f};
    sandbox3d_scroll_policy policy = {0};
    policy.pointer_in_viewport = true;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_ZOOM); /* hover remains conventional */
    policy.viewport_focused = sandbox3d_camera_update_scroll_focus(
        false, true, true, true, true, false);
    HENKA_TEST_ASSERT(policy.viewport_focused);
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_ORBIT);
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, (henka_vec2){0,1}) ==
        SANDBOX3D_SCROLL_ACTION_ORBIT); /* Windows vertical-wheel fallback */
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, (henka_vec2){1,0}) ==
        SANDBOX3D_SCROLL_ACTION_ORBIT);
    policy.pointer_in_viewport = false;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_ORBIT); /* retained focus, no competing owner */
    policy.ui_owns_pointer = true;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_NONE); /* panel takes priority */
    policy.pointer_in_viewport = true;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_NONE); /* compass/toolbar takes priority */
    HENKA_TEST_ASSERT(!sandbox3d_camera_update_scroll_focus(true, true, true, true, true, true));
    HENKA_TEST_ASSERT(!sandbox3d_camera_update_scroll_focus(true, true, true, true, false, false));
    HENKA_TEST_ASSERT(!sandbox3d_camera_update_scroll_focus(true, false, true, false, true, false));
    HENKA_TEST_ASSERT(!sandbox3d_camera_update_scroll_focus(true, true, false, false, true, false));
    HENKA_TEST_ASSERT(sandbox3d_camera_update_scroll_focus(true, true, true, false, false, true));
    policy.ui_owns_pointer = false;
    policy.blocked = true;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_NONE); /* active pinch, capture or authoring */
    policy.blocked = false;
    policy.ctrl = true;
    policy.alt = true;
    policy.shift = true;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_ZOOM); /* pinch emulation overrides all */
    policy.ctrl = false;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_ORBIT);
    policy.alt = false;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_PAN);
    policy.shift = false;
    policy.focused_scroll_zoom = true;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_ZOOM);
    policy.orbit_tool = true;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_ORBIT);
    policy.orbit_tool = false;
    policy.pan_tool = true;
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, scroll) ==
        SANDBOX3D_SCROLL_ACTION_PAN);
    HENKA_TEST_ASSERT(sandbox3d_camera_resolve_scroll_action(policy, (henka_vec2){NAN,1}) ==
        SANDBOX3D_SCROLL_ACTION_NONE);
}

static void sandbox3d_camera_test_selected_pivot(void)
{
    const henka_vec3 remembered = {17.0f, 6.0f, -3.0f};
    const henka_vec3 fallback = {0.0f, 0.0f, 0.0f};
    const henka_bounds selected = {{4.0f, 2.0f, -7.0f}, {1.0f, 2.0f, 3.0f}};
    const henka_bounds replacement = {{-3.0f, 5.0f, 9.0f}, {2.0f, 2.0f, 2.0f}};
    const henka_bounds face = {{4.5f, 2.25f, -6.0f}, {0.5f, 0.5f, 0.0f}};
    henka_camera camera = henka_camera_create_perspective(1.0471975512f, 1.0f, .1f, 1000.0f);
    camera.position = (henka_vec3){4.0f, 2.0f, 3.0f};
    henka_vec3 pivot = sandbox3d_camera_navigation_target(NULL, &selected, &remembered, fallback);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(pivot, selected.center)), 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(sandbox3d_camera_apply_scroll_navigation(&camera, &pivot,
        SANDBOX3D_SCROLL_NAVIGATION_ORBIT, (henka_vec2){.25f,-.5f}, .003f, 600.0f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(pivot, selected.center)), 0.0f, .0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(camera.position, selected.center)), 10.0f, .0001f);
    henka_vec2 projected;
    float depth;
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 800, 600,
        selected.center, &projected, &depth) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.x, 400.0f, .001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.y, 300.0f, .001f);
    pivot = sandbox3d_camera_navigation_target(NULL, &replacement, &selected.center, fallback);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(pivot, replacement.center)), 0.0f, .0001f);
    pivot = sandbox3d_camera_navigation_target(&face, &selected, &remembered, fallback);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(pivot, face.center)), 0.0f, .0001f);
    pivot = sandbox3d_camera_navigation_target(NULL, NULL, &remembered, fallback);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(pivot, remembered)), 0.0f, .0001f);
}

static bool sandbox3d_camera_test_bounds_inside(const henka_camera* camera,
    henka_bounds bounds, henka_viewport full, henka_viewport safe, const henka_ui_rect* blocked)
{
    float left=100000.0f,right=-100000.0f,top=100000.0f,bottom=-100000.0f;
    for(size_t i=0U;i<8U;++i)
    {
        const henka_vec3 corner={bounds.center.x+((i&1U)?bounds.extents.x:-bounds.extents.x),
            bounds.center.y+((i&2U)?bounds.extents.y:-bounds.extents.y),
            bounds.center.z+((i&4U)?bounds.extents.z:-bounds.extents.z)};
        henka_vec2 p={0};float depth=0.f;
        if(henka_camera_world_to_screen(camera,full.width,full.height,corner,&p,&depth)!=HENKA_SUCCESS)
            return false;
        left=fminf(left,p.x+(float)full.x);right=fmaxf(right,p.x+(float)full.x);
        top=fminf(top,p.y+(float)full.y);bottom=fmaxf(bottom,p.y+(float)full.y);
    }
    return left>=(float)safe.x-.01f&&top>=(float)safe.y-.01f&&
        right<=(float)(safe.x+safe.width)+.01f&&bottom<=(float)(safe.y+safe.height)+.01f&&
        (!blocked||right<=blocked->x||left>=blocked->x+blocked->width||
            bottom<=blocked->y||top>=blocked->y+blocked->height);
}
static void sandbox3d_camera_test_aperture_framing(void)
{
    const henka_viewport full={302,84,612,620}, safe={302,230,612,474};
    const henka_bounds cube={{0,.5f,0},{.5f,.5f,.5f}};
    const henka_vec3 face_center={0,.5f,.5f};
    henka_camera camera=henka_camera_create_perspective(60.0f*HENKA_DEG_TO_RAD,612.0f/620.0f,.1f,1000.0f);
    camera.yaw_radians=-1.57079637f;
    camera.pitch_radians=-.479999989f;
    camera.position=henka_vec3_subtract(face_center,henka_vec3_scale(henka_camera_get_forward(&camera),1.56266725f));
    /* Exact product post-orbit camera radius and pitch from the clipped
     * native screenshot. The measured top lies behind the modeling toolbar. */
    HENKA_TEST_ASSERT(!sandbox3d_camera_test_bounds_inside(&camera,cube,full,safe,NULL));
    const float fov=camera.field_of_view_radians,aspect=camera.aspect_ratio;
    camera.pitch_radians=-.45f;
    HENKA_TEST_ASSERT(sandbox3d_camera_frame_bounds_in_aperture(&camera,cube,full,safe,NULL));
    HENKA_TEST_ASSERT(sandbox3d_camera_test_bounds_inside(&camera,cube,full,safe,NULL));
    HENKA_TEST_ASSERT(camera.field_of_view_radians==fov && camera.aspect_ratio==aspect);
    const float distance=henka_vec3_length(henka_vec3_subtract(camera.position,cube.center));
    HENKA_TEST_ASSERT(distance>1.56266725f);
    HENKA_TEST_ASSERT(henka_camera_orbit_target(&camera,cube.center,0.0f,-.03f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(camera.position,cube.center)),distance,.0001f);
    HENKA_TEST_ASSERT(sandbox3d_camera_test_bounds_inside(&camera,cube,full,safe,NULL));
    henka_vec2 projected;float depth;
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera,full.width,full.height,cube.center,&projected,&depth)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.x,306.0f,.001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.y,310.0f,.001f);
    /* Selecting a modeling face remains a distinct, legitimate orbit
     * center. The real startup cube's first face click/wheel motion still
     * needs to keep its visible whole geometry below the toolbar. */
    camera.pitch_radians=-.45f;
    HENKA_TEST_ASSERT(sandbox3d_camera_frame_bounds_in_aperture(&camera,cube,full,safe,NULL));
    const float face_radius=henka_vec3_length(henka_vec3_subtract(camera.position,face_center));
    HENKA_TEST_ASSERT(henka_camera_orbit_target(&camera,face_center,0.0f,-.03f));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(henka_vec3_subtract(camera.position,face_center)),face_radius,.0001f);
    HENKA_TEST_ASSERT(sandbox3d_camera_test_bounds_inside(&camera,cube,full,safe,NULL));

    const henka_viewport narrow={22,20,344,496}, narrow_safe={22,100,344,416};
    const henka_ui_rect right_compass={252,112,110,136},left_compass={26,112,110,136};
    const henka_bounds taller={{12,4,-3},{.6f,2.0f,.5f}};
    for(size_t i=0U;i<2U;++i)
    {
        camera=henka_camera_create_orthographic(8.0f,344.0f/496.0f,.1f,1000.0f);
        camera.yaw_radians=-1.57079637f;camera.pitch_radians=0.0f;
        const henka_ui_rect* overlay=i==0U?&right_compass:&left_compass;
        HENKA_TEST_ASSERT(sandbox3d_camera_frame_bounds_in_aperture(&camera,taller,narrow,narrow_safe,overlay));
        HENKA_TEST_ASSERT(sandbox3d_camera_test_bounds_inside(&camera,taller,narrow,narrow_safe,overlay));
        HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.aspect_ratio,344.0f/496.0f,.0001f);
        HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera,narrow.width,narrow.height,taller.center,&projected,&depth)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.x,172.0f,.001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(projected.y,248.0f,.001f);
    }
    const henka_camera unchanged=camera;
    HENKA_TEST_ASSERT(!sandbox3d_camera_frame_bounds_in_aperture(&camera,taller,narrow,
        (henka_viewport){22,300,344,216},NULL));
    HENKA_TEST_ASSERT(henka_camera_equal(&camera,&unchanged));
    const henka_ui_rect center_cover={170,240,40,60};
    HENKA_TEST_ASSERT(!sandbox3d_camera_frame_bounds_in_aperture(&camera,taller,narrow,narrow_safe,&center_cover));
    HENKA_TEST_ASSERT(henka_camera_equal(&camera,&unchanged));
}

void henka_test_sandbox3d_camera_tools(void)
{
    henka_bounds content_bounds;
    henka_bounds preferred_bounds;
    henka_camera camera;
    henka_entity content_a;
    henka_entity content_b;
    henka_entity ground;
    henka_entity helper;
    henka_entity hidden;
    henka_scene* scene;
    henka_vec2 screen_point;
    float depth;
    henka_camera_preset preset;

    sandbox3d_camera_test_click_scroll_focus();
    sandbox3d_camera_test_selected_pivot();
    sandbox3d_camera_test_aperture_framing();
    sandbox3d_camera_test_zoom_delta();
    sandbox3d_camera_test_zoom_partition();
    sandbox3d_camera_test_scroll_navigation();

    scene = NULL;

    HENKA_TEST_ASSERT(
        henka_scene_create(&scene) == HENKA_SUCCESS);

    ground =
        henka_scene_create_entity_named(
            scene,
            "Locked Foundation");

    helper =
        henka_scene_create_entity_named(
            scene,
            "Editor Helper");

    hidden =
        henka_scene_create_entity_named(
            scene,
            "Hidden Giant");

    content_a =
        henka_scene_create_entity_named(
            scene,
            "Content A");

    content_b =
        henka_scene_create_entity_named(
            scene,
            "Content B");

    HENKA_TEST_ASSERT(
        ground != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(
        helper != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(
        hidden != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(
        content_a != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(
        content_b != HENKA_INVALID_ENTITY);

    sandbox3d_camera_test_set_bounds(
        scene,
        ground,
        (henka_vec3){0.0f, 0.0f, 0.0f},
        (henka_vec3){500.0f, 1.0f, 500.0f});

    sandbox3d_camera_test_set_bounds(
        scene,
        helper,
        (henka_vec3){1000.0f, 1000.0f, 1000.0f},
        (henka_vec3){500.0f, 500.0f, 500.0f});

    sandbox3d_camera_test_set_bounds(
        scene,
        hidden,
        (henka_vec3){-1000.0f, -1000.0f, -1000.0f},
        (henka_vec3){500.0f, 500.0f, 500.0f});

    sandbox3d_camera_test_set_bounds(
        scene,
        content_a,
        (henka_vec3){-2.0f, 1.0f, 0.0f},
        (henka_vec3){1.0f, 1.0f, 1.0f});

    sandbox3d_camera_test_set_bounds(
        scene,
        content_b,
        (henka_vec3){4.0f, 2.0f, 2.0f},
        (henka_vec3){2.0f, 2.0f, 1.0f});

    HENKA_TEST_ASSERT(
        henka_scene_set_entity_flags(
            scene,
            ground,
            HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED) ==
        HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_scene_set_entity_flags(
            scene,
            helper,
            HENKA_SCENE_ENTITY_FLAG_HELPER) ==
        HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_scene_set_entity_visible(
            scene,
            hidden,
            false) == HENKA_SUCCESS);

    /*
     * No preferred user object:
     *
     * locked ground + helper + hidden objects must not destroy framing.
     */
    HENKA_TEST_ASSERT(
        sandbox3d_camera_resolve_focus_bounds(
            scene,
            HENKA_INVALID_ENTITY,
            NULL,
            &content_bounds));

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.center.x,
        1.5f,
        0.0001f);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.center.y,
        2.0f,
        0.0001f);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.center.z,
        1.0f,
        0.0001f);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.extents.x,
        4.5f,
        0.0001f);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.extents.y,
        2.0f,
        0.0001f);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.extents.z,
        2.0f,
        0.0001f);

    /*
     * A normal preferred user object takes precedence.
     */
    preferred_bounds =
        (henka_bounds){
            {-2.0f, 1.0f, 0.0f},
            {1.0f, 1.0f, 1.0f}};

    HENKA_TEST_ASSERT(
        sandbox3d_camera_resolve_focus_bounds(
            scene,
            content_a,
            &preferred_bounds,
            &content_bounds));

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.center.x,
        -2.0f,
        0.0001f);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.center.y,
        1.0f,
        0.0001f);

    /*
     * A selected locked foundation is deliberately not auto-framed.
     * The useful editable scene content wins instead.
     */
    preferred_bounds =
        (henka_bounds){
            {0.0f, 0.0f, 0.0f},
            {500.0f, 1.0f, 500.0f}};

    HENKA_TEST_ASSERT(
        sandbox3d_camera_resolve_focus_bounds(
            scene,
            ground,
            &preferred_bounds,
            &content_bounds));

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.center.x,
        1.5f,
        0.0001f);

    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        content_bounds.extents.x,
        4.5f,
        0.0001f);

    /*
     * Every preset must deterministically center the same bounds.
     */
    for (preset = HENKA_CAMERA_PRESET_PERSPECTIVE_3D;
         preset < HENKA_CAMERA_PRESET_COUNT;
         preset = (henka_camera_preset)(preset + 1))
    {
        henka_camera first_pose;

        camera =
            henka_camera_create_perspective(
                60.0f * HENKA_DEG_TO_RAD,
                1280.0f / 720.0f,
                0.1f,
                1000.0f);

        HENKA_TEST_ASSERT(
            sandbox3d_camera_apply_framed_preset(
                &camera,
                preset,
                content_bounds));

        HENKA_TEST_ASSERT(
            henka_camera_world_to_screen(
                &camera,
                1280,
                720,
                content_bounds.center,
                &screen_point,
                &depth) == HENKA_SUCCESS);

        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            screen_point.x,
            640.0f,
            0.75f);

        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            screen_point.y,
            360.0f,
            0.75f);

        first_pose = camera;

        HENKA_TEST_ASSERT(
            sandbox3d_camera_apply_framed_preset(
                &camera,
                preset,
                content_bounds));

        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            camera.position.x,
            first_pose.position.x,
            0.0001f);

        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            camera.position.y,
            first_pose.position.y,
            0.0001f);

        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            camera.position.z,
            first_pose.position.z,
            0.0001f);

        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            camera.yaw_radians,
            first_pose.yaw_radians,
            0.0001f);

        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            camera.pitch_radians,
            first_pose.pitch_radians,
            0.0001f);

        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            camera.orthographic_height,
            first_pose.orthographic_height,
            0.0001f);
    }

    HENKA_TEST_ASSERT(
        !sandbox3d_camera_resolve_focus_bounds(
            NULL,
            HENKA_INVALID_ENTITY,
            NULL,
            &content_bounds));

    HENKA_TEST_ASSERT(
        !sandbox3d_camera_resolve_focus_bounds(
            scene,
            HENKA_INVALID_ENTITY,
            NULL,
            NULL));

    henka_scene_destroy(scene);
}

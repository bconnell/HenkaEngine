#include "test_suite.h"

#include <math.h>
#include <string.h>

#include <henka/camera.h>
#include <henka/camera_follow.h>
#include <henka/core.h>

/* Independent legacy matrix-to-pixel oracle. Exact float operation order,
 * including rejection of nonfinite and points behind the camera, is retained. */
static henka_result henka_test_camera_projection_reference(const henka_camera* camera,
    int width,int height,henka_vec3 point,henka_vec2* screen,float* depth)
{
    *screen=(henka_vec2){0,0};*depth=0;
    if(!isfinite(point.x)||!isfinite(point.y)||!isfinite(point.z))return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_mat4 matrix=henka_mat4_multiply(henka_camera_get_projection_matrix(camera),
        henka_camera_get_view_matrix(camera));
    const float world[4]={point.x,point.y,point.z,1};float clip[4];
    for(size_t i=0;i<4U;++i)clip[i]=matrix.m[i]*world[0]+matrix.m[4U+i]*world[1]+
        matrix.m[8U+i]*world[2]+matrix.m[12U+i]*world[3];
    for(size_t i=0;i<4U;++i)if(!isfinite(clip[i]))return HENKA_ERROR_INVALID_ARGUMENT;
    if(clip[3]<=0.00001f)return HENKA_ERROR_UNKNOWN;
    const float x=clip[0]/clip[3],y=clip[1]/clip[3],z=clip[2]/clip[3];
    if(!isfinite(x)||!isfinite(y)||!isfinite(z))return HENKA_ERROR_INVALID_ARGUMENT;
    const float sx=(x*0.5f+0.5f)*(float)width,sy=(1.0f-(y*0.5f+0.5f))*(float)height;
    if(!isfinite(sx)||!isfinite(sy))return HENKA_ERROR_INVALID_ARGUMENT;
    *screen=(henka_vec2){sx,sy};*depth=z;return HENKA_SUCCESS;
}

static void henka_test_prepared_projection(void)
{
    for(int projection=0;projection<2;++projection)
    {
        henka_camera camera=projection?henka_camera_create_orthographic(12.9f,1.7f,0.2f,400.0f):
            henka_camera_create_perspective(0.7f,1.7f,0.2f,400.0f);
        camera.position=(henka_vec3){-1.2f,2.1f,3.2f};camera.yaw_radians=0.4f;camera.pitch_radians=-0.3f;
        camera.roll_radians=0.25f;
        henka_camera_prepared_projection prepared;
        HENKA_TEST_ASSERT(henka_camera_prepare_projection(&camera,1279,721,&prepared)==HENKA_SUCCESS);
        const henka_camera before=camera;
        for(int z=-4;z<=4;++z)for(int x=-4;x<=4;++x)for(int y=-4;y<=4;++y)
        {
            const henka_vec3 point={(float)x*1.7f,(float)y*2.2f,(float)z*3.7f};
            henka_vec2 expected,ordinary,actual;float dz,ordinary_depth,actual_depth;
            const henka_result reference=henka_test_camera_projection_reference(&camera,1279,721,point,&expected,&dz);
            HENKA_TEST_ASSERT(henka_camera_world_to_screen_prepared(&prepared,point,&actual,&actual_depth)==reference);
            HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera,1279,721,point,&ordinary,&ordinary_depth)==reference);
            HENKA_TEST_ASSERT(expected.x==actual.x&&expected.y==actual.y&&dz==actual_depth);
            HENKA_TEST_ASSERT(expected.x==ordinary.x&&expected.y==ordinary.y&&dz==ordinary_depth);
        }
        camera.position.x+=5.0f;
        henka_vec2 expected,actual;float dz,actual_depth;
        const henka_vec3 point={2,4,-8};
        const henka_result reference=henka_test_camera_projection_reference(&before,1279,721,point,&expected,&dz);
        HENKA_TEST_ASSERT(henka_camera_world_to_screen_prepared(&prepared,point,&actual,&actual_depth)==reference);
        HENKA_TEST_ASSERT(expected.x==actual.x&&expected.y==actual.y&&dz==actual_depth);
        HENKA_TEST_ASSERT(henka_camera_world_to_screen_prepared(&prepared,(henka_vec3){NAN,0,0},&actual,&actual_depth)==HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(actual.x==0&&actual.y==0&&actual_depth==0);
        HENKA_TEST_ASSERT(henka_camera_prepare_projection(&camera,0,721,&prepared)==HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_camera_world_to_screen_prepared(&prepared,point,&actual,&actual_depth)==HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(actual.x==0&&actual.y==0&&actual_depth==0);
        HENKA_TEST_ASSERT(henka_camera_prepare_projection(NULL,1279,721,&prepared)==HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_camera_prepare_projection(&camera,1279,721,NULL)==HENKA_ERROR_INVALID_ARGUMENT);
    }
}

static void henka_test_directional_look(void)
{
    henka_camera start = henka_camera_create_perspective(1.0f, 1.0f, 0.1f, 100.0f);
    start.yaw_radians = 0.0f;
    start.pitch_radians = 0.0f;
    start.roll_radians = 0.2f;
    start.position = (henka_vec3){1.0f,2.0f,3.0f};
    henka_camera one = start, many = start;
    HENKA_TEST_ASSERT(henka_camera_apply_directional_look(&one,1.0f,1.0f,1.0f,1.0)==HENKA_SUCCESS);
    for (unsigned i=0U;i<60U;++i)
        HENKA_TEST_ASSERT(henka_camera_apply_directional_look(&many,1.0f,1.0f,1.0f,1.0/60.0)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(one.yaw_radians,many.yaw_radians,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(one.pitch_radians,many.pitch_radians,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hypotf(one.yaw_radians,one.pitch_radians),1.0f,0.00001f);
    HENKA_TEST_ASSERT(one.position.x==start.position.x && one.position.y==start.position.y &&
        one.position.z==start.position.z && one.roll_radians==start.roll_radians);
    const henka_camera before=one;
    HENKA_TEST_ASSERT(henka_camera_apply_directional_look(&one,0,0,1,1)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_camera_equal(&one,&before));
    HENKA_TEST_ASSERT(henka_camera_apply_directional_look(&one,NAN,1,1,1)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_camera_apply_directional_look(&one,2,0,1,1)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_camera_apply_directional_look(&one,1,0,-1,1)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_camera_apply_directional_look(&one,1,0,1,-1)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_camera_equal(&one,&before));
    HENKA_TEST_ASSERT(henka_camera_apply_directional_look(&one,0,-1,1,10)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(one.pitch_radians>-1.56f);
}

void henka_test_camera(void)
{
    henka_test_prepared_projection();
    henka_test_directional_look();
    henka_bounds bounds;
    henka_camera camera;
    henka_camera invalid_camera;
    henka_ray corner_ray;
    henka_ray ray;
    henka_vec2 screen_point;
    henka_vec3 focus_target;
    henka_vec3 forward;
    henka_vec3 preset_target;
    henka_vec3 right;
    henka_vec3 up;
    henka_camera before;
    henka_scene* camera_scene;
    uint64_t camera_revision;
    henka_camera updated_camera;
    float depth;
    float previous_yaw;

    /* Selection is bounded by the real camera frustum at every screen
     * point. Orthographic rays keep parallel direction and distinct origins. */
    for (int projection=0; projection<2; ++projection)
    {
        henka_camera pick = projection==0 ?
            henka_camera_create_perspective(60.0f*HENKA_DEG_TO_RAD,16.0f/9.0f,0.25f,40.0f) :
            henka_camera_create_orthographic(10.0f,16.0f/9.0f,0.25f,40.0f);
        const henka_vec3 f=henka_camera_get_forward(&pick);
        const henka_vec2 positions[]={{640,360},{1,1},{1279,719}};
        for (size_t i=0;i<sizeof(positions)/sizeof(positions[0]);++i)
        {
            henka_ray segment; float length=0.0f;
            HENKA_TEST_ASSERT(henka_camera_screen_pick_segment(&pick,1280,720,positions[i],&segment,&length)==HENKA_SUCCESS);
            const henka_vec3 start_delta=henka_vec3_subtract(segment.origin,pick.position);
            const henka_vec3 end_delta=henka_vec3_add(start_delta,henka_vec3_scale(segment.direction,length));
            HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_dot(f,start_delta),pick.near_plane,0.0002f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_dot(f,end_delta),pick.far_plane,0.0002f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(segment.direction),1.0f,0.0001f);
            if (projection==1)
                HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_dot(f,segment.direction),1.0f,0.0001f);
        }
        depth=17.0f; ray.origin=(henka_vec3){1.0f,2.0f,3.0f};
        HENKA_TEST_ASSERT(henka_camera_screen_pick_segment(&pick,0,720,positions[0],&ray,&depth)!=HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(depth,0.0f,0.0f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(ray.origin),0.0f,0.0f);
        HENKA_TEST_ASSERT(henka_camera_screen_pick_segment(&pick,1280,720,positions[0],NULL,&depth)!=HENKA_SUCCESS);
    }

    camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 16.0f / 9.0f, 0.1f, 100.0f);
    HENKA_TEST_ASSERT(henka_camera_is_valid(&camera));
    camera_scene = NULL;
    HENKA_TEST_ASSERT(henka_scene_create(&camera_scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_camera(camera_scene, &camera) == HENKA_SUCCESS);
    camera_revision = henka_scene_get_render_revision(camera_scene);
    HENKA_TEST_ASSERT(henka_scene_set_camera(camera_scene, &camera) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(camera_scene) == camera_revision);
    updated_camera = camera;
    updated_camera.yaw_radians += 0.1f;
    HENKA_TEST_ASSERT(henka_scene_set_camera(camera_scene, &updated_camera) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(camera_scene) == camera_revision + 1U);
    henka_scene_destroy(camera_scene);
    invalid_camera = henka_camera_create_perspective(NAN, 0.0f, -1.0f, NAN);
    HENKA_TEST_ASSERT(henka_camera_is_valid(&invalid_camera));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(invalid_camera.field_of_view_radians, 60.0f * HENKA_DEG_TO_RAD, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(invalid_camera.aspect_ratio, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(invalid_camera.near_plane, 0.1f, 0.0001f);
    HENKA_TEST_ASSERT(invalid_camera.far_plane > invalid_camera.near_plane);
    invalid_camera = henka_camera_create_orthographic(NAN, NAN, NAN, NAN);
    HENKA_TEST_ASSERT(henka_camera_is_valid(&invalid_camera));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(invalid_camera.orthographic_height, 6.0f, 0.0001f);

    henka_camera_apply_mouse_look(&camera, 1.25f, 99.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.yaw_radians, (-HENKA_PI * 0.5f) + 1.25f, 0.0001);
    HENKA_TEST_ASSERT(camera.pitch_radians < 1.56f);

    henka_camera_apply_mouse_look(&camera, 0.0f, -999.0f);
    HENKA_TEST_ASSERT(camera.pitch_radians > -1.56f);
    HENKA_TEST_ASSERT(henka_camera_clamp_pitch(999.0f) < 1.56f);
    HENKA_TEST_ASSERT(henka_camera_clamp_pitch(-999.0f) > -1.56f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_camera_clamp_pitch(NAN), 0.0f, 0.0001f);
    previous_yaw = camera.yaw_radians;
    henka_camera_apply_mouse_look(&camera, NAN, 0.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.yaw_radians, previous_yaw, 0.0001f);

    bounds = (henka_bounds){{0.0f, 0.5f, 0.0f}, {0.5f, 0.5f, 0.5f}};
    HENKA_TEST_ASSERT(henka_camera_focus_on_bounds(&camera, bounds));
    HENKA_TEST_ASSERT(henka_camera_frame_bounds(&camera, bounds, -HENKA_PI * 0.5f, -0.35f));
    HENKA_TEST_ASSERT(henka_camera_screen_point_to_ray(&camera, 1280, 720, (henka_vec2){640.0f, 360.0f}, &ray) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(ray.direction), 1.0f, 0.0001f);
    forward = henka_camera_get_forward(&camera);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(
        &camera,
        1280,
        720,
        henka_vec3_add(camera.position, henka_vec3_scale(forward, 5.0f)),
        &screen_point,
        NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.x, 640.0f, 0.5f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.y, 360.0f, 0.5f);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(
        &camera,
        1280,
        720,
        henka_vec3_subtract(camera.position, henka_vec3_scale(forward, 5.0f)),
        &screen_point,
        NULL) != HENKA_SUCCESS);

    invalid_camera = camera;
    invalid_camera.position.x = NAN;
    screen_point = (henka_vec2){123.0f, 456.0f};
    depth = 9.0f;
    HENKA_TEST_ASSERT(!henka_camera_is_valid(&invalid_camera));
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(
        &invalid_camera,
        1280,
        720,
        (henka_vec3){0.0f, 0.0f, 0.0f},
        &screen_point,
        &depth) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(depth, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_camera_screen_point_to_ray(
        &camera,
        1280,
        720,
        (henka_vec2){NAN, 0.0f},
        &ray) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ray.direction.z, -1.0f, 0.0001f);
    HENKA_TEST_ASSERT(!henka_camera_focus_on_bounds(
        &camera,
        (henka_bounds){{0.0f, 0.0f, 0.0f}, {NAN, 1.0f, 1.0f}}));
    HENKA_TEST_ASSERT(!henka_camera_orbit_target(&camera, bounds.center, NAN, 0.0f));

    focus_target = bounds.center;
    HENKA_TEST_ASSERT(henka_camera_orbit_target(&camera, focus_target, 0.4f, 0.2f));
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera, focus_target));
    HENKA_TEST_ASSERT(henka_camera_look_at_with_up(
        &camera,
        henka_vec3_add(camera.position, (henka_vec3){1.0f, 0.0f, 0.0f}),
        (henka_vec3){0.0f, -1.0f, 0.0f}));
    forward = henka_camera_get_forward(&camera);
    up = henka_camera_get_up(&camera);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(forward.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_dot(up, (henka_vec3){0.0f, -1.0f, 0.0f}), 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(!henka_camera_look_at_with_up(
        &camera,
        henka_vec3_add(camera.position, forward),
        forward));
    /* At this float-coordinate boundary, a unit +X view step rounds back
     * to the camera position. The original -Z view remains representable. */
    invalid_camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 1.0f, 0.1f, 100.0f);
    invalid_camera.position = (henka_vec3){16777216.0f, 0.0f, 0.0f};
    invalid_camera.pitch_radians = 0.0f;
    HENKA_TEST_ASSERT(henka_camera_is_valid(&invalid_camera));
    before = invalid_camera;
    HENKA_TEST_ASSERT(!henka_camera_look_at(
        &invalid_camera, (henka_vec3){16777232.0f, 0.0f, 0.0f}));
    HENKA_TEST_ASSERT(memcmp(&before, &invalid_camera, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(henka_camera_is_valid(&invalid_camera));
    HENKA_TEST_ASSERT(!henka_camera_look_at_with_up(
        &invalid_camera,
        (henka_vec3){16777232.0f, 0.0f, 0.0f},
        (henka_vec3){0.0f, 1.0f, 0.0f}));
    HENKA_TEST_ASSERT(memcmp(&before, &invalid_camera, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(henka_camera_is_valid(&invalid_camera));
    HENKA_TEST_ASSERT(henka_camera_pan_target(&camera, &focus_target, 0.5f, 0.25f));
    HENKA_TEST_ASSERT(henka_camera_dolly_target(&camera, focus_target, -0.75f, 0.5f));
    HENKA_TEST_ASSERT(henka_camera_look_at(&camera, focus_target));
    forward = henka_camera_get_forward(&camera);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(
        &camera,
        1280,
        720,
        henka_vec3_add(camera.position, henka_vec3_scale(forward, 5.0f)),
        &screen_point,
        NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.x, 640.0f, 1.5f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.y, 360.0f, 1.5f);

    HENKA_TEST_ASSERT(strcmp(henka_camera_preset_get_label(HENKA_CAMERA_PRESET_PERSPECTIVE_3D), "Perspective 3D") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_camera_preset_get_label(HENKA_CAMERA_PRESET_SIDE_2_5D), "Side 2.5D") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_camera_preset_get_label(HENKA_CAMERA_PRESET_TOP_DOWN_2_5D), "Top-down 2.5D") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_camera_preset_get_label(HENKA_CAMERA_PRESET_ISOMETRIC_2_5D), "Isometric 2.5D") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_camera_preset_get_label(HENKA_CAMERA_PRESET_COUNT), "Unknown") == 0);

    preset_target = (henka_vec3){0.0f, 0.5f, 0.0f};
    HENKA_TEST_ASSERT(henka_camera_apply_preset(NULL, HENKA_CAMERA_PRESET_SIDE_2_5D, preset_target) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_camera_apply_preset(&camera, HENKA_CAMERA_PRESET_COUNT, preset_target) == HENKA_ERROR_INVALID_ARGUMENT);

    camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 16.0f / 9.0f, 0.1f, 100.0f);
    HENKA_TEST_ASSERT(henka_camera_apply_preset(&camera, HENKA_CAMERA_PRESET_SIDE_2_5D, preset_target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(camera.projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.roll_radians, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.pitch_radians, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 1280, 720, preset_target, &screen_point, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.x, 640.0f, 0.5f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.y, 360.0f, 0.5f);

    HENKA_TEST_ASSERT(henka_camera_screen_point_to_ray(&camera, 1280, 720, (henka_vec2){0.0f, 0.0f}, &ray) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_camera_screen_point_to_ray(&camera, 1280, 720, (henka_vec2){1280.0f, 720.0f}, &corner_ray) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ray.direction.x, corner_ray.direction.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ray.direction.y, corner_ray.direction.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ray.direction.z, corner_ray.direction.z, 0.0001f);
    HENKA_TEST_ASSERT(henka_vec3_length(henka_vec3_subtract(ray.origin, corner_ray.origin)) > 1.0f);

    HENKA_TEST_ASSERT(henka_camera_zoom_orthographic(&camera, 0.5f, 2.0f, 20.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.orthographic_height, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_camera_zoom_orthographic(&camera, 0.01f, 2.0f, 20.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.orthographic_height, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_camera_zoom_orthographic(&camera, 100.0f, 2.0f, 20.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.orthographic_height, 20.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_camera_zoom_orthographic(&camera, 0.0f, 2.0f, 20.0f) == HENKA_ERROR_INVALID_ARGUMENT);

    bounds = (henka_bounds){{1.0f, 2.0f, 3.0f}, {2.0f, 1.0f, 3.0f}};
    HENKA_TEST_ASSERT(henka_camera_frame_bounds(&camera, bounds, camera.yaw_radians, camera.pitch_radians));
    HENKA_TEST_ASSERT(camera.orthographic_height > 3.5f);
    HENKA_TEST_ASSERT(camera.orthographic_height < 4.5f);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 1280, 720, bounds.center, &screen_point, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.x, 640.0f, 0.5f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.y, 360.0f, 0.5f);

    HENKA_TEST_ASSERT(henka_camera_apply_preset(&camera, HENKA_CAMERA_PRESET_TOP_DOWN_2_5D, preset_target) == HENKA_SUCCESS);
    forward = henka_camera_get_forward(&camera);
    right = henka_camera_get_right(&camera);
    up = henka_camera_get_up(&camera);
    HENKA_TEST_ASSERT(forward.y < -0.999f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(forward), 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(right), 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(up), 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_dot(forward, right), 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_dot(forward, up), 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_camera_screen_point_to_ray(&camera, 1280, 720, (henka_vec2){640.0f, 360.0f}, &ray) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(ray.direction.y < -0.999f);
    HENKA_TEST_ASSERT(henka_camera_world_to_screen(&camera, 1280, 720, preset_target, &screen_point, NULL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.x, 640.0f, 0.5f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(screen_point.y, 360.0f, 0.5f);

    HENKA_TEST_ASSERT(henka_camera_apply_preset(&camera, HENKA_CAMERA_PRESET_ISOMETRIC_2_5D, preset_target) == HENKA_SUCCESS);
    forward = henka_camera_get_forward(&camera);
    HENKA_TEST_ASSERT(forward.x < 0.0f);
    HENKA_TEST_ASSERT(forward.y < 0.0f);
    HENKA_TEST_ASSERT(forward.z < 0.0f);
    HENKA_TEST_ASSERT(camera.projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC);

    HENKA_TEST_ASSERT(henka_camera_apply_preset(&camera, HENKA_CAMERA_PRESET_PERSPECTIVE_3D, preset_target) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(camera.projection_mode == HENKA_CAMERA_PROJECTION_PERSPECTIVE);
    HENKA_TEST_ASSERT(henka_camera_zoom_orthographic(&camera, 0.5f, 2.0f, 20.0f) == HENKA_ERROR_INVALID_ARGUMENT);

    camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 16.0f / 9.0f, 0.1f, 100.0f);
    camera.field_of_view_radians = HENKA_PI;
    before = camera;
    HENKA_TEST_ASSERT(henka_camera_apply_preset(&camera, HENKA_CAMERA_PRESET_PERSPECTIVE_3D, preset_target) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.position.x, before.position.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.position.y, before.position.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.position.z, before.position.z, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.yaw_radians, before.yaw_radians, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.pitch_radians, before.pitch_radians, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.roll_radians, before.roll_radians, 0.0001f);
    HENKA_TEST_ASSERT(camera.projection_mode == before.projection_mode);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.field_of_view_radians, before.field_of_view_radians, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.orthographic_height, before.orthographic_height, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.near_plane, before.near_plane, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.far_plane, before.far_plane, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.aspect_ratio, before.aspect_ratio, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.movement_speed, before.movement_speed, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(camera.fast_movement_multiplier, before.fast_movement_multiplier, 0.0001f);

    {
        henka_camera_follow_desc follow_desc;
        henka_camera followed_camera;
        henka_camera_follow_desc invalid_desc;
        henka_scene* follow_scene = NULL;
        henka_entity follow_target;
        henka_entity follow_parent;
        henka_entity follow_child;
        henka_transform target_transform;
        henka_transform parent_transform;
        henka_transform child_transform;

        HENKA_TEST_ASSERT(henka_scene_create(&follow_scene) == HENKA_SUCCESS);
        followed_camera = henka_camera_create_perspective(
            60.0f * HENKA_DEG_TO_RAD, 16.0f / 9.0f, 0.1f, 100.0f);
        HENKA_TEST_ASSERT(henka_scene_set_camera(follow_scene, &followed_camera) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_camera(follow_scene, &before) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_camera_follow_desc_default().position_lag_seconds == 0.0);

        follow_target = henka_scene_create_entity_named(follow_scene, "Camera Target");
        HENKA_TEST_ASSERT(follow_target != HENKA_INVALID_ENTITY);
        target_transform = henka_transform_identity();
        target_transform.position = (henka_vec3){5.0f, 2.0f, -3.0f};
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
            follow_scene, follow_target, target_transform) == HENKA_SUCCESS);

        follow_desc = henka_camera_follow_desc_default();
        follow_desc.position_offset = (henka_vec3){0.0f, 2.0f, -6.0f};
        follow_desc.look_at_offset = (henka_vec3){0.0f, 1.0f, 0.0f};
        HENKA_TEST_ASSERT(henka_camera_follow_scene_entity(
            follow_scene, follow_target, &follow_desc, 1.0 / 60.0) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_camera(follow_scene, &followed_camera) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.x, 5.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.y, 4.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.z, -9.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            henka_vec3_dot(
                henka_camera_get_forward(&followed_camera),
                henka_vec3_normalize((henka_vec3){0.0f, -1.0f, 6.0f})),
            1.0f,
            0.0001f);

        /* A short lag must retain the target's fractional coordinates when
         * the camera returns from a distant shot. */
        followed_camera.position.x = 65536.0f;
        HENKA_TEST_ASSERT(henka_scene_set_camera(follow_scene, &followed_camera) == HENKA_SUCCESS);
        target_transform.position.x = 0.001f;
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
            follow_scene, follow_target, target_transform) == HENKA_SUCCESS);
        follow_desc.position_lag_seconds = 0.001;
        HENKA_TEST_ASSERT(henka_camera_follow_scene_entity(
            follow_scene, follow_target, &follow_desc, 0.1) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_camera(follow_scene, &followed_camera) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.x, target_transform.position.x, 0.000001f);

        target_transform.position.x = 15.0f;
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
            follow_scene, follow_target, target_transform) == HENKA_SUCCESS);
        follow_desc.position_lag_seconds = 1.0;
        before = followed_camera;
        HENKA_TEST_ASSERT(henka_camera_follow_scene_entity(
            follow_scene, follow_target, &follow_desc, 0.1) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_camera(follow_scene, &followed_camera) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(followed_camera.position.x > before.position.x);
        HENKA_TEST_ASSERT(followed_camera.position.x < 15.0f);

        /* Camera follow must consume the child's effective world transform,
         * not the stale local transform, when a live parent moves. */
        follow_parent = henka_scene_create_entity_named(
            follow_scene, "Camera Follow Parent");
        follow_child = henka_scene_create_entity_named(
            follow_scene, "Camera Follow Child");
        HENKA_TEST_ASSERT(follow_parent != HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(follow_child != HENKA_INVALID_ENTITY);
        parent_transform = henka_transform_identity();
        parent_transform.position = (henka_vec3){10.0f, 1.0f, 2.0f};
        child_transform = henka_transform_identity();
        child_transform.position = (henka_vec3){2.0f, 3.0f, -4.0f};
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
            follow_scene, follow_parent, parent_transform) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
            follow_scene, follow_child, child_transform) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
            follow_scene,
            follow_child,
            follow_parent,
            HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);
        follow_desc.position_lag_seconds = 0.0;
        HENKA_TEST_ASSERT(henka_camera_follow_scene_entity(
            follow_scene, follow_child, &follow_desc, 0.0) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_camera(
            follow_scene, &followed_camera) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.x, 12.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.y, 6.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.z, -8.0f, 0.0001f);

        parent_transform.position.x = 20.0f;
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
            follow_scene, follow_parent, parent_transform) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_camera_follow_scene_entity(
            follow_scene, follow_child, &follow_desc, 0.0) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_camera(
            follow_scene, &followed_camera) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.x, 22.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.y, 6.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(followed_camera.position.z, -8.0f, 0.0001f);

        henka_scene_destroy_entity(follow_scene, follow_child);
        henka_scene_destroy_entity(follow_scene, follow_parent);

        invalid_desc = follow_desc;
        invalid_desc.position_lag_seconds = -1.0;
        before = followed_camera;
        camera_revision = henka_scene_get_render_revision(follow_scene);
        HENKA_TEST_ASSERT(henka_camera_follow_scene_entity(
            follow_scene, follow_target, &invalid_desc, 0.1) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_scene_get_camera(follow_scene, &followed_camera) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&before, &followed_camera, sizeof(before)) == 0);
        HENKA_TEST_ASSERT(henka_scene_get_render_revision(follow_scene) == camera_revision);
        HENKA_TEST_ASSERT(henka_camera_follow_scene_entity(
            follow_scene, follow_target, &follow_desc, -0.1) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_scene_get_camera(follow_scene, &followed_camera) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&before, &followed_camera, sizeof(before)) == 0);

        HENKA_TEST_ASSERT(henka_scene_get_render_revision(follow_scene) == camera_revision);
        henka_scene_destroy_entity(follow_scene, follow_target);
        camera_revision = henka_scene_get_render_revision(follow_scene);
        HENKA_TEST_ASSERT(henka_camera_follow_scene_entity(
            follow_scene, follow_target, &follow_desc, 0.1) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_scene_get_camera(follow_scene, &followed_camera) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&before, &followed_camera, sizeof(before)) == 0);
        HENKA_TEST_ASSERT(henka_scene_get_render_revision(follow_scene) == camera_revision);
        henka_scene_destroy(follow_scene);
    }
}

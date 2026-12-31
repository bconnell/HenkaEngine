#ifndef HENKA_CAMERA_H
#define HENKA_CAMERA_H

#include <stdbool.h>

#include <henka/math.h>
#include <henka/result.h>

struct henka_engine;

typedef enum henka_camera_projection_mode
{
    HENKA_CAMERA_PROJECTION_PERSPECTIVE = 0,
    HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC
} henka_camera_projection_mode;

typedef enum henka_camera_preset
{
    HENKA_CAMERA_PRESET_PERSPECTIVE_3D = 0,
    HENKA_CAMERA_PRESET_SIDE_2_5D,
    HENKA_CAMERA_PRESET_TOP_DOWN_2_5D,
    HENKA_CAMERA_PRESET_ISOMETRIC_2_5D,
    HENKA_CAMERA_PRESET_COUNT
} henka_camera_preset;

typedef struct henka_ray
{
    henka_vec3 origin;
    henka_vec3 direction;
} henka_ray;

/* Two-sided triangle intersection, inclusive edges and ray parameter range
 * [0, maximum_distance]. Direction need not be normalized: the returned
 * parameter is a world distance only for unit directions. Weights are the
 * barycentric coefficients of second and third; outputs are optional and
 * remain unchanged on misses or invalid inputs. */
bool henka_ray_intersects_triangle(
    henka_ray ray,
    henka_vec3 first,
    henka_vec3 second,
    henka_vec3 third,
    float maximum_distance,
    float* out_distance, henka_vec2* weights);
/* Same intersection core, optionally rejecting back faces according to
 * counterclockwise winding (a ray approaching its front is accepted). */
bool henka_ray_intersects_triangle_with_culling(
    henka_ray ray,
    henka_vec3 first,
    henka_vec3 second,
    henka_vec3 third,
    float maximum_distance,
    bool cull_backfaces,
    float* out_distance, henka_vec2* weights);

typedef struct henka_bounds
{
    henka_vec3 center;
    henka_vec3 extents;
} henka_bounds;

typedef struct henka_camera
{
    henka_vec3 position;
    float yaw_radians;
    float pitch_radians;
    float roll_radians;
    henka_camera_projection_mode projection_mode;
    float field_of_view_radians;
    float orthographic_height;
    float near_plane;
    float far_plane;
    float aspect_ratio;
    float movement_speed;
    float fast_movement_multiplier;
} henka_camera;

henka_camera henka_camera_create_perspective(float field_of_view_radians, float aspect_ratio, float near_plane, float far_plane);
bool henka_camera_is_valid(const henka_camera* camera);
/* Exact value equality for revision and no-op decisions. */
bool henka_camera_equal(const henka_camera* left, const henka_camera* right);
henka_camera henka_camera_create_orthographic(float orthographic_height, float aspect_ratio, float near_plane, float far_plane);
const char* henka_camera_preset_get_label(henka_camera_preset preset);
/* Applies a preset atomically; a failed request leaves the camera unchanged. */
henka_result henka_camera_apply_preset(henka_camera* camera, henka_camera_preset preset, henka_vec3 target);
henka_result henka_camera_zoom_orthographic(
    henka_camera* camera,
    float zoom_factor,
    float minimum_height,
    float maximum_height);
henka_mat4 henka_camera_get_view_matrix(const henka_camera* camera);
henka_mat4 henka_camera_get_projection_matrix(const henka_camera* camera);
henka_vec3 henka_camera_get_forward(const henka_camera* camera);
henka_vec3 henka_camera_get_right(const henka_camera* camera);
henka_vec3 henka_camera_get_up(const henka_camera* camera);
void henka_camera_set_aspect_ratio(henka_camera* camera, float aspect_ratio);
float henka_camera_clamp_pitch(float pitch_radians);
void henka_camera_reset(henka_camera* camera, const henka_camera* source);
bool henka_camera_look_at(henka_camera* camera, henka_vec3 target);
bool henka_camera_look_at_with_up(
    henka_camera* camera,
    henka_vec3 target,
    henka_vec3 up);
void henka_camera_move_relative(henka_camera* camera, henka_vec3 local_direction, float distance);
bool henka_camera_focus_on_bounds(henka_camera* camera, henka_bounds bounds);
bool henka_camera_frame_bounds(henka_camera* camera, henka_bounds bounds, float yaw_radians, float pitch_radians);
bool henka_camera_orbit_target(henka_camera* camera, henka_vec3 target, float delta_yaw_radians, float delta_pitch_radians);
bool henka_camera_pan_target(henka_camera* camera, henka_vec3* target, float delta_right, float delta_up);
bool henka_camera_dolly_target(henka_camera* camera, henka_vec3 target, float delta_distance, float minimum_distance);
henka_result henka_camera_screen_point_to_ray(
    const henka_camera* camera,
    int framebuffer_width,
    int framebuffer_height,
    henka_vec2 screen_position,
    henka_ray* out_ray);
/* Normalized screen ray from the near plane to the far plane. */
henka_result henka_camera_screen_pick_segment(
    const henka_camera* camera, int width, int height, henka_vec2 point,
    henka_ray* out_ray, float* out_length);
/* Value snapshot for repeated projections from the same camera and viewport.
 * Prepare again after any camera or viewport change. No allocations or retained
 * camera pointer; caller must not modify fields in a prepared snapshot. */
typedef struct henka_camera_prepared_projection
{
    henka_mat4 view_projection;
    int framebuffer_width, framebuffer_height;
} henka_camera_prepared_projection;
henka_result henka_camera_prepare_projection(const henka_camera* camera, int framebuffer_width,
    int framebuffer_height, henka_camera_prepared_projection* out);
henka_result henka_camera_world_to_screen_prepared(const henka_camera_prepared_projection* prepared,
    henka_vec3 world_position, henka_vec2* out_screen_position, float* out_depth);
henka_result henka_camera_world_to_screen(
    const henka_camera* camera,
    int framebuffer_width,
    int framebuffer_height,
    henka_vec3 world_position,
    henka_vec2* out_screen_position,
    float* out_depth);
void henka_camera_move_fly(henka_camera* camera, const struct henka_engine* engine, double delta_seconds);
void henka_camera_apply_mouse_look(henka_camera* camera, float delta_yaw_radians, float delta_pitch_radians);
/* Signed normalized look axes, independent of any input device. The vector is
 * normalized when necessary, so diagonal input cannot exceed the requested
 * angular speed. Time is in seconds; invalid input leaves the camera intact. */
henka_result henka_camera_apply_directional_look(henka_camera* camera,
    float yaw_axis, float pitch_axis, float radians_per_second, double delta_seconds);

#endif

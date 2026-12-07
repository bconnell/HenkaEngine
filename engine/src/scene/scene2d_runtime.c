#include <henka/scene2d_runtime.h>

#include <math.h>
#include <stdlib.h>

#define HENKA_2D_YAW (-1.57079632679489661923f)
#define HENKA_2D_LIMIT 1000000.0

static bool bounded(double value) { return isfinite(value) && fabs(value) <= HENKA_2D_LIMIT; }
static bool point_valid(henka_vec2 value) { return bounded(value.x) && bounded(value.y); }
static bool viewport_valid(henka_camera2d_viewport v)
{
    return v.width > 0 && v.width <= 16384 && v.height > 0 && v.height <= 16384;
}
static bool height_valid(double height) { return isfinite(height) && height >= 0.001 && height <= HENKA_2D_LIMIT; }
static bool pose_valid(const henka_camera* c)
{
    return c != NULL && c->projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC &&
        c->yaw_radians == HENKA_2D_YAW && c->pitch_radians == 0.0f && c->roll_radians == 0.0f &&
        bounded(c->position.x) && bounded(c->position.y) && bounded(c->position.z) &&
        height_valid(c->orthographic_height) && isfinite(c->near_plane) && c->near_plane >= 0.001f &&
        isfinite(c->far_plane) && c->far_plane > c->near_plane && c->far_plane <= (float)HENKA_2D_LIMIT &&
        isfinite(c->aspect_ratio) && c->aspect_ratio > 0.0f;
}
static bool view_valid(const henka_camera* c, henka_camera2d_viewport v)
{
    return viewport_valid(v) && pose_valid(c) && c->aspect_ratio == (float)v.width / (float)v.height;
}
static bool set_center(henka_camera* c, double x, double y)
{
    if (!bounded(x) || !bounded(y)) return false;
    c->position.x = (float)x;
    c->position.y = (float)y;
    return true;
}
static double scale_of(const henka_camera* c, henka_camera2d_viewport v)
{
    return (double)v.height / c->orthographic_height;
}
static double clamp_value(double x, double lo, double hi) { return fmax(lo, fmin(hi, x)); }

henka_result henka_camera2d_configure(henka_camera* c, henka_camera2d_viewport v, henka_vec2 center, float height)
{
    henka_camera next;
    if (c == NULL || !viewport_valid(v) || !point_valid(center) || !height_valid(height))
        return HENKA_ERROR_INVALID_ARGUMENT;
    next = *c;
    next.position.x = center.x; next.position.y = center.y;
    next.yaw_radians = HENKA_2D_YAW; next.pitch_radians = 0.0f; next.roll_radians = 0.0f;
    next.projection_mode = HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC;
    next.orthographic_height = height; next.aspect_ratio = (float)v.width / (float)v.height;
    if (!view_valid(&next, v) || !isfinite(next.movement_speed) || next.movement_speed < 0.0f ||
        !isfinite(next.fast_movement_multiplier) || next.fast_movement_multiplier <= 0.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *c = next;
    return HENKA_SUCCESS;
}
henka_result henka_camera2d_resize(henka_camera* c, henka_camera2d_viewport v)
{
    if (!pose_valid(c) || !viewport_valid(v)) return HENKA_ERROR_INVALID_ARGUMENT;
    c->aspect_ratio = (float)v.width / (float)v.height;
    return HENKA_SUCCESS;
}
henka_result henka_camera2d_world_to_screen(const henka_camera* c, henka_camera2d_viewport v,
    henka_vec2 world, henka_vec2* out)
{
    double x, y, s;
    if (!view_valid(c, v) || !point_valid(world) || out == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    s = scale_of(c, v);
    x = (world.x - (double)c->position.x) * s + v.width * 0.5;
    y = (c->position.y - (double)world.y) * s + v.height * 0.5;
    *out = (henka_vec2){(float)x, (float)y};
    return HENKA_SUCCESS;
}
henka_result henka_camera2d_screen_to_world(const henka_camera* c, henka_camera2d_viewport v,
    henka_vec2 screen, henka_vec2* out)
{
    double x, y, s;
    if (!view_valid(c, v) || !isfinite(screen.x) || !isfinite(screen.y) || out == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    s = scale_of(c, v);
    x = c->position.x + (screen.x - v.width * 0.5) / s;
    y = c->position.y - (screen.y - v.height * 0.5) / s;
    if (!bounded(x) || !bounded(y)) return HENKA_ERROR_NUMERIC_RANGE;
    *out = (henka_vec2){(float)x, (float)y};
    return HENKA_SUCCESS;
}
henka_result henka_camera2d_pan(henka_camera* c, henka_camera2d_viewport v, henka_vec2 delta)
{
    double s;
    if (!view_valid(c, v) || !point_valid(delta)) return HENKA_ERROR_INVALID_ARGUMENT;
    s = scale_of(c, v);
    return set_center(c, c->position.x - delta.x / s, c->position.y + delta.y / s) ?
        HENKA_SUCCESS : HENKA_ERROR_NUMERIC_RANGE;
}
henka_result henka_camera2d_zoom_at(henka_camera* c, henka_camera2d_viewport v, henka_vec2 anchor,
    float factor, float minimum_height, float maximum_height)
{
    henka_camera next;
    double old_scale, new_scale, dx, dy;
    if (!view_valid(c, v) || !point_valid(anchor) || !isfinite(factor) || factor <= 0.0f ||
        !height_valid(minimum_height) || !height_valid(maximum_height) || minimum_height > maximum_height)
        return HENKA_ERROR_INVALID_ARGUMENT;
    next = *c;
    next.orthographic_height = (float)clamp_value((double)c->orthographic_height / factor, minimum_height, maximum_height);
    old_scale = scale_of(c, v); new_scale = scale_of(&next, v);
    dx = anchor.x - v.width * 0.5; dy = v.height * 0.5 - anchor.y;
    if (!set_center(&next, c->position.x + dx / old_scale - dx / new_scale,
        c->position.y + dy / old_scale - dy / new_scale)) return HENKA_ERROR_NUMERIC_RANGE;
    *c = next;
    return HENKA_SUCCESS;
}
henka_result henka_camera2d_pixel_align(henka_camera* c, henka_camera2d_viewport v,
    float pixels_per_unit, unsigned int integer_zoom)
{
    henka_camera next;
    double s, x, y, height;
    if (!view_valid(c, v) || !isfinite(pixels_per_unit) || pixels_per_unit < 0.0625f ||
        pixels_per_unit > 4096.0f || integer_zoom == 0U || integer_zoom > 64U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    s = (double)pixels_per_unit * integer_zoom;
    height = v.height / s;
    if (!height_valid(height)) return HENKA_ERROR_NUMERIC_RANGE;
    next = *c; next.orthographic_height = (float)height;
    s = scale_of(&next, v);
    x = (round(c->position.x * s - v.width * 0.5) + v.width * 0.5) / s;
    y = (round(c->position.y * s - v.height * 0.5) + v.height * 0.5) / s;
    if (!set_center(&next, x, y) ||
        fabs(next.position.x * s - x * s) > 0.01 || fabs(next.position.y * s - y * s) > 0.01)
        return HENKA_ERROR_NUMERIC_RANGE;
    *c = next;
    return HENKA_SUCCESS;
}
static double fit_axis(double center, double lo, double hi, double half)
{
    if (hi - lo < 2.0 * half) return (lo + hi) * 0.5;
    return clamp_value(center, lo + half, hi - half);
}
henka_result henka_camera2d_clamp(henka_camera* c, henka_camera2d_viewport v, henka_camera2d_bounds bounds)
{
    double half_y, half_x;
    if (!view_valid(c, v) || !point_valid(bounds.minimum) || !point_valid(bounds.maximum) ||
        bounds.minimum.x > bounds.maximum.x || bounds.minimum.y > bounds.maximum.y)
        return HENKA_ERROR_INVALID_ARGUMENT;
    half_y = c->orthographic_height * 0.5; half_x = half_y * v.width / v.height;
    return set_center(c, fit_axis(c->position.x, bounds.minimum.x, bounds.maximum.x, half_x),
        fit_axis(c->position.y, bounds.minimum.y, bounds.maximum.y, half_y)) ?
        HENKA_SUCCESS : HENKA_ERROR_NUMERIC_RANGE;
}
henka_result henka_camera2d_follow_target(henka_camera* c, henka_camera2d_viewport v,
    henka_vec2 target, henka_vec2 velocity, henka_camera2d_follow f, float dt, const henka_camera2d_bounds* bounds)
{
    henka_camera next;
    double dx, dy, alpha;
    henka_result result;
    if (!view_valid(c, v) || !point_valid(target) || !point_valid(velocity) || !point_valid(f.dead_zone) ||
        f.dead_zone.x < 0.0f || f.dead_zone.y < 0.0f || !isfinite(f.look_ahead_seconds) ||
        f.look_ahead_seconds < 0.0f || f.look_ahead_seconds > 10.0f || !isfinite(f.responsiveness) ||
        f.responsiveness < 0.0f || f.responsiveness > 1000.0f || !isfinite(dt) || dt < 0.0f || dt > 60.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    next = *c;
    dx = target.x + (double)velocity.x * f.look_ahead_seconds - c->position.x;
    dy = target.y + (double)velocity.y * f.look_ahead_seconds - c->position.y;
    dx -= clamp_value(dx, -f.dead_zone.x * 0.5, f.dead_zone.x * 0.5);
    dy -= clamp_value(dy, -f.dead_zone.y * 0.5, f.dead_zone.y * 0.5);
    alpha = -expm1(-(double)f.responsiveness * dt);
    if (!set_center(&next, c->position.x + dx * alpha, c->position.y + dy * alpha))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (bounds != NULL && (result = henka_camera2d_clamp(&next, v, *bounds)) != HENKA_SUCCESS) return result;
    *c = next;
    return HENKA_SUCCESS;
}
henka_result henka_camera2d_parallax(henka_vec2 delta, henka_vec2 factor, henka_vec2* out)
{
    double x, y;
    if (!point_valid(delta) || !point_valid(factor) || out == NULL ||
        factor.x < 0.0f || factor.x > 4.0f || factor.y < 0.0f || factor.y > 4.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    x = delta.x * (1.0 - factor.x); y = delta.y * (1.0 - factor.y);
    if (!bounded(x) || !bounded(y)) return HENKA_ERROR_NUMERIC_RANGE;
    *out = (henka_vec2){(float)x, (float)y};
    return HENKA_SUCCESS;
}

henka_result henka_sprite2d_sample_clip(const henka_sprite2d_frame* frames, size_t count,
    henka_sprite2d_playback playback, uint64_t ticks, henka_sprite2d_sample* out)
{
    uint64_t duration = 0U, period;
    henka_sprite2d_sample sample = {0};
    if (frames == NULL || out == NULL || count == 0U || count > HENKA_SPRITE2D_MAX_FRAMES ||
        (playback != HENKA_SPRITE2D_ONCE && playback != HENKA_SPRITE2D_LOOP && playback != HENKA_SPRITE2D_PING_PONG))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = 0U; i < count; ++i)
    {
        if (frames[i].region_id == 0U || frames[i].duration_ticks == 0U) return HENKA_ERROR_INVALID_ARGUMENT;
        duration += frames[i].duration_ticks;
    }
    period = duration;
    if (playback == HENKA_SPRITE2D_PING_PONG && count > 2U)
        period += duration - frames[0].duration_ticks - frames[count - 1U].duration_ticks;
    if (playback == HENKA_SPRITE2D_ONCE && ticks >= duration)
    {
        sample.finished = true; ticks = duration - 1U;
    }
    else if (playback != HENKA_SPRITE2D_ONCE) ticks %= period;
    for (size_t step = 0U; step < (playback == HENKA_SPRITE2D_PING_PONG && count > 2U ? 2U * count - 2U : count); ++step)
    {
        size_t i = step < count ? step : 2U * count - 2U - step;
        if (ticks < frames[i].duration_ticks)
        {
            sample.region_id = frames[i].region_id; sample.frame_index = i;
            sample.elapsed_ticks = (uint32_t)ticks; sample.reverse = step >= count;
            *out = sample; return HENKA_SUCCESS;
        }
        ticks -= frames[i].duration_ticks;
    }
    return HENKA_ERROR_INVALID_STATE;
}

static bool tint_valid(henka_vec4 t)
{
    return t.x >= 0.0f && t.x <= 1.0f && t.y >= 0.0f && t.y <= 1.0f &&
        t.z >= 0.0f && t.z <= 1.0f && t.w >= 0.0f && t.w <= 1.0f;
}
static bool make_draw(const henka_sprite2d_item* item, size_t index, henka_sprite2d_draw* draw)
{
    henka_scene2d_transform world;
    henka_sprite2d_quad quad;
    double cosine, sine;
    if (item->entity_id == 0U || item->texture_key == 0U || !tint_valid(item->tint) ||
        henka_scene2d_transform_decode(&item->world, &world) != HENKA_SUCCESS ||
        henka_sprite2d_build_quad(&item->region, &quad) != HENKA_SUCCESS) return false;
    cosine = cos(world.rotation_radians); sine = sin(world.rotation_radians);
    draw->source_index = index; draw->entity_id = item->entity_id;
    draw->texture_key = item->texture_key; draw->material_key = item->material_key;
    draw->layer = item->layer; draw->order = item->order; draw->depth = world.depth;
    for (size_t i = 0U; i < 4U; ++i)
    {
        double x = quad.position[i].x * (double)world.scale.x, y = quad.position[i].y * (double)world.scale.y;
        double wx = world.position.x + x * cosine - y * sine, wy = world.position.y + x * sine + y * cosine;
        if (!bounded(wx) || !bounded(wy)) return false;
        draw->vertices[i] = (henka_sprite2d_vertex){{(float)wx, (float)wy, world.depth}, quad.uv[i], item->tint};
    }
    return true;
}
henka_result henka_sprite2d_validate_item(const henka_sprite2d_item* item)
{
    henka_sprite2d_draw candidate;
    return item != NULL && make_draw(item,0U,&candidate) ?
        HENKA_SUCCESS : HENKA_ERROR_INVALID_ARGUMENT;
}

static int compare_draw(const void* a, const void* b)
{
    const henka_sprite2d_draw* l = a; const henka_sprite2d_draw* r = b;
#define CMP(field) if (l->field != r->field) return l->field < r->field ? -1 : 1
    CMP(layer); CMP(order); CMP(depth); CMP(entity_id); CMP(source_index);
#undef CMP
    return 0;
}
henka_result henka_sprite2d_prepare(const henka_camera* c, henka_camera2d_viewport v,
    const henka_sprite2d_item* items, size_t count, henka_sprite2d_draw* draws,
    henka_sprite2d_batch* batches, size_t capacity, size_t* out_draw_count, size_t* out_batch_count)
{
    size_t used = 0U, batch_count = 0U;
    double half_y, half_x;
    henka_sprite2d_draw candidate;
    if (!view_valid(c, v) || out_draw_count == NULL || out_batch_count == NULL || out_draw_count == out_batch_count ||
        count > HENKA_SPRITE2D_MAX_DRAWS || capacity < count ||
        (count != 0U && (items == NULL || draws == NULL || batches == NULL))) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = 0U; i < count; ++i)
        if (!make_draw(&items[i], i, &candidate)) return HENKA_ERROR_INVALID_ARGUMENT;
    half_y = c->orthographic_height * 0.5; half_x = half_y * v.width / v.height;
    for (size_t i = 0U; i < count; ++i)
    {
        double min_x, max_x, min_y, max_y, distance;
        if (!items[i].visible || items[i].tint.w == 0.0f) continue;
        (void)make_draw(&items[i], i, &candidate);
        distance = c->position.z - (double)candidate.depth;
        if (distance < c->near_plane || distance > c->far_plane) continue;
        min_x = max_x = candidate.vertices[0].position.x; min_y = max_y = candidate.vertices[0].position.y;
        for (size_t j = 1U; j < 4U; ++j)
        {
            min_x = fmin(min_x, candidate.vertices[j].position.x); max_x = fmax(max_x, candidate.vertices[j].position.x);
            min_y = fmin(min_y, candidate.vertices[j].position.y); max_y = fmax(max_y, candidate.vertices[j].position.y);
        }
        if (max_x < c->position.x - half_x || min_x > c->position.x + half_x ||
            max_y < c->position.y - half_y || min_y > c->position.y + half_y) continue;
        draws[used++] = candidate;
    }
    if (used > 1U) qsort(draws, used, sizeof(*draws), compare_draw);
    for (size_t i = 0U; i < used; ++i)
    {
        if (batch_count == 0U || batches[batch_count - 1U].texture_key != draws[i].texture_key ||
            batches[batch_count - 1U].material_key != draws[i].material_key)
            batches[batch_count++] = (henka_sprite2d_batch){i, 1U, draws[i].texture_key, draws[i].material_key};
        else ++batches[batch_count - 1U].count;
    }
    *out_draw_count = used; *out_batch_count = batch_count;
    return HENKA_SUCCESS;
}

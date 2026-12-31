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
    if (next.orthographic_height == c->orthographic_height) return HENKA_SUCCESS;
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
henka_result henka_camera2d_validate_profile(const henka_camera2d_profile* p)
{
    if (!p || !point_valid(p->follow.dead_zone) || p->follow.dead_zone.x<0 || p->follow.dead_zone.y<0 ||
        !isfinite(p->follow.look_ahead_seconds) || p->follow.look_ahead_seconds<0 || p->follow.look_ahead_seconds>10 ||
        !isfinite(p->follow.responsiveness) || p->follow.responsiveness<0 || p->follow.responsiveness>1000)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->bounded && (!point_valid(p->bounds.minimum) || !point_valid(p->bounds.maximum) ||
        p->bounds.minimum.x>p->bounds.maximum.x || p->bounds.minimum.y>p->bounds.maximum.y))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->pixel_aligned && (!isfinite(p->pixels_per_unit) || p->pixels_per_unit<0.0625f ||
        p->pixels_per_unit>4096 || !p->integer_zoom || p->integer_zoom>64))
        return HENKA_ERROR_INVALID_ARGUMENT;
    return HENKA_SUCCESS;
}

static bool profile_snap_axis(double center,double scale,double pixels,double lo,double hi,double half,
    double authored_scale,double* out)
{
    /* For a viewport larger than the authored interval, its midpoint is
     * the sole legal center (same policy as camera2d_clamp). */
    double low=lo+half,high=hi-half;
    const double phase=pixels*0.5;
    if (low>=high)
    {
        /* Test the only legal center against the authored grid first.
         * A rounded orthographic height can shift an exact grid point
         * across ceil/floor even when the projected pixel is unchanged. */
        const double midpoint=(lo+hi)*0.5;
        const double projected=midpoint*scale-phase;
        const double authored=midpoint*authored_scale-phase;
        const double index=projected==round(projected) ? projected : round(authored);
        const float rounded=(float)midpoint;
        if ((projected!=index && authored!=index) ||
            fabs((double)rounded-midpoint)>0.000001 ||
            fabs((double)rounded*scale-(index+phase))>0.01) return false;
        *out=rounded;
        return true;
    }
    const double first=ceil(low*scale-phase),last=floor(high*scale-phase);
    if (first>last) return false;
    const double index=clamp_value(round(center*scale-phase),first,last);
    const double value=(index+phase)/scale;
    const float rounded=(float)value;
    if (!bounded(value) || fabs((double)rounded*scale-(index+phase))>0.01 ||
        (double)rounded<low-0.000001 || (double)rounded>high+0.000001) return false;
    *out=rounded;
    return true;
}

static henka_result profile_height(henka_camera* camera,henka_camera2d_viewport viewport,
    const henka_camera2d_profile* p)
{
    if (p->pixel_aligned)
    {
        const double height=viewport.height/((double)p->pixels_per_unit*p->integer_zoom);
        if (!height_valid(height)) return HENKA_ERROR_NUMERIC_RANGE;
        camera->orthographic_height=(float)height;
    }
    return HENKA_SUCCESS;
}

henka_result henka_camera2d_apply_profile(const henka_camera* previous,henka_camera2d_viewport viewport,
    const henka_camera2d_profile* p,bool follow,henka_vec2 target,henka_vec2 velocity,float dt,
    henka_camera* continuous,henka_camera* presentation)
{
    if (!previous || !continuous || !presentation || continuous==presentation ||
        !isfinite(dt) || dt<0 || dt>60 ||
        henka_camera2d_validate_profile(p)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera next=*previous;
    henka_result r=henka_camera2d_resize(&next,viewport);
    if (r!=HENKA_SUCCESS) return r;
    r=profile_height(&next,viewport,p);
    if (r!=HENKA_SUCCESS) return r;
    if (follow)
    {
        r=henka_camera2d_follow_target(&next,viewport,target,velocity,p->follow,dt,NULL);
        if (r!=HENKA_SUCCESS) return r;
    }
    if (p->bounded)
    {
        r=henka_camera2d_clamp(&next,viewport,p->bounds);
        if (r!=HENKA_SUCCESS) return r;
    }
    henka_camera view=next;
    if (p->pixel_aligned)
    {
        if (!p->bounded) r=henka_camera2d_pixel_align(&view,viewport,p->pixels_per_unit,p->integer_zoom);
        else
        {
            const double scale=scale_of(&view,viewport);
            const double authored_scale=(double)p->pixels_per_unit*p->integer_zoom;
            double x,y;
            if (!profile_snap_axis(next.position.x,scale,viewport.width,p->bounds.minimum.x,p->bounds.maximum.x,
                    viewport.width/(2.0*scale),authored_scale,&x) ||
                !profile_snap_axis(next.position.y,scale,viewport.height,p->bounds.minimum.y,p->bounds.maximum.y,
                    viewport.height/(2.0*scale),authored_scale,&y) || !set_center(&view,x,y))
                return HENKA_ERROR_NUMERIC_RANGE;
        }
        if (r!=HENKA_SUCCESS) return r;
    }
    *continuous=next;*presentation=view;return HENKA_SUCCESS;
}
henka_result henka_camera2d_effect_validate(const henka_camera2d_effect* e)
{
    if (!e || !e->duration_ticks || e->duration_ticks>3600U ||
        !e->period_ticks || e->period_ticks>3600U ||
        !isfinite(e->shake_pixels.x) || !isfinite(e->shake_pixels.y) ||
        e->shake_pixels.x<0 || e->shake_pixels.y<0 ||
        e->shake_pixels.x>4096 || e->shake_pixels.y>4096 ||
        !isfinite(e->zoom_delta) || e->zoom_delta< -0.75f || e->zoom_delta>3.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    return HENKA_SUCCESS;
}

henka_result henka_camera2d_effect_sample(const henka_camera* base,henka_camera2d_viewport viewport,
    const henka_camera2d_profile* profile,const henka_camera2d_effect* effect,
    uint64_t elapsed,henka_camera* presentation)
{
    if (!base || !presentation || henka_camera2d_validate_profile(profile)!=HENKA_SUCCESS ||
        henka_camera2d_effect_validate(effect)!=HENKA_SUCCESS ||
        (profile->pixel_aligned && effect->zoom_delta!=0.0f))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera next=*base;
    henka_result r=henka_camera2d_resize(&next,viewport);
    if (r!=HENKA_SUCCESS) return r;
    /* Convert framebuffer amplitudes using the final lens, even when
     * the input camera still has its pre-resize orthographic height. */
    r=profile_height(&next,viewport,profile);
    if (r!=HENKA_SUCCESS) return r;
    if (elapsed<effect->duration_ticks)
    {
        const double pi=3.14159265358979323846;
        const double progress=(double)elapsed/effect->duration_ticks;
        const double envelope=1.0-progress;
        const double phase=2.0*pi*((double)(elapsed%effect->period_ticks)/effect->period_ticks);
        const double seed_x=2.0*pi*(double)(effect->seed&UINT64_C(65535))/65536.0;
        const double seed_y=2.0*pi*(double)((effect->seed>>16)&UINT64_C(65535))/65536.0;
        const double height=(double)next.orthographic_height*(1.0+effect->zoom_delta*sin(pi*progress));
        if (!height_valid(height)) return HENKA_ERROR_NUMERIC_RANGE;
        next.orthographic_height=(float)height;
        const double scale=scale_of(&next,viewport);
        if (!set_center(&next,next.position.x+effect->shake_pixels.x*envelope*envelope*sin(phase+seed_x)/scale,
            next.position.y+effect->shake_pixels.y*envelope*envelope*cos(phase+seed_y)/scale))
            return HENKA_ERROR_NUMERIC_RANGE;
    }
    henka_camera ignored,view;
    r=henka_camera2d_apply_profile(&next,viewport,profile,false,(henka_vec2){0,0},
        (henka_vec2){0,0},0,&ignored,&view);
    if (r==HENKA_SUCCESS) *presentation=view;
    return r;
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


typedef struct sprite_clip_schedule
{
    size_t steps;
    uint64_t period;
} sprite_clip_schedule;

static size_t clip_frame_index(size_t count, size_t step)
{
    return step < count ? step : 2U * count - 2U - step;
}

static bool clip_schedule(const henka_sprite2d_frame* frames, size_t count,
    henka_sprite2d_playback playback, sprite_clip_schedule* out)
{
    uint64_t duration = 0U;
    if (frames == NULL || count == 0U || count > HENKA_SPRITE2D_MAX_FRAMES ||
        (playback != HENKA_SPRITE2D_ONCE && playback != HENKA_SPRITE2D_LOOP &&
            playback != HENKA_SPRITE2D_PING_PONG)) return false;
    for (size_t i = 0U; i < count; ++i)
    {
        if (frames[i].region_id == 0U || frames[i].duration_ticks == 0U) return false;
        duration += frames[i].duration_ticks;
    }
    out->steps = count;
    out->period = duration;
    if (playback == HENKA_SPRITE2D_PING_PONG && count > 2U)
    {
        out->steps = 2U * count - 2U;
        out->period += duration - frames[0].duration_ticks - frames[count-1U].duration_ticks;
    }
    return true;
}

henka_result henka_sprite2d_sample_clip(const henka_sprite2d_frame* frames, size_t count,
    henka_sprite2d_playback playback, uint64_t ticks, henka_sprite2d_sample* out)
{
    sprite_clip_schedule schedule;
    henka_sprite2d_sample sample = {0};
    if (out == NULL || !clip_schedule(frames,count,playback,&schedule))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (playback == HENKA_SPRITE2D_ONCE && ticks >= schedule.period)
    {
        sample.finished = true;
        ticks = schedule.period - 1U;
    }
    else if (playback != HENKA_SPRITE2D_ONCE) ticks %= schedule.period;
    for (size_t step = 0U; step < schedule.steps; ++step)
    {
        size_t i = clip_frame_index(count,step);
        if (ticks < frames[i].duration_ticks)
        {
            sample.region_id = frames[i].region_id;
            sample.frame_index = i;
            sample.elapsed_ticks = (uint32_t)ticks;
            sample.reverse = step >= count;
            *out = sample;
            return HENKA_SUCCESS;
        }
        ticks -= frames[i].duration_ticks;
    }
    return HENKA_ERROR_INVALID_STATE;
}

/* Each boundary consumes at least one tick, so the prefix count cannot
 * exceed ticks and cycle multiplication/addition cannot overflow. */
static uint64_t clip_event_prefix(const henka_sprite2d_frame* frames, size_t count,
    henka_sprite2d_playback playback, sprite_clip_schedule schedule, uint64_t ticks)
{
    uint64_t result = 0U;
    if (playback == HENKA_SPRITE2D_ONCE)
    {
        if (ticks >= schedule.period) return (uint64_t)schedule.steps;
    }
    else
    {
        result = (ticks / schedule.period) * (uint64_t)schedule.steps;
        ticks %= schedule.period;
    }
    for (size_t step = 0U; step < schedule.steps; ++step)
    {
        uint32_t duration = frames[clip_frame_index(count,step)].duration_ticks;
        if (ticks < duration) break;
        ticks -= duration;
        ++result;
    }
    return result;
}

henka_result henka_sprite2d_clip_events(const henka_sprite2d_frame* frames, size_t count,
    henka_sprite2d_playback playback, uint64_t previous_tick, uint64_t current_tick,
    henka_sprite2d_event* events, size_t capacity, uint64_t* required_count)
{
    sprite_clip_schedule schedule;
    uint64_t required, phase, tick;
    size_t step = 0U;
    if (required_count == NULL || (events == NULL && capacity != 0U) ||
        previous_tick > current_tick || !clip_schedule(frames,count,playback,&schedule))
        return HENKA_ERROR_INVALID_ARGUMENT;
    required = clip_event_prefix(frames,count,playback,schedule,current_tick) -
        clip_event_prefix(frames,count,playback,schedule,previous_tick);
    *required_count = required;
    if (events == NULL || required == 0U) return HENKA_SUCCESS;
    if (required > HENKA_SPRITE2D_MAX_EVENTS || required > capacity)
        return HENKA_ERROR_LIMIT;

    phase = playback == HENKA_SPRITE2D_ONCE ? previous_tick : previous_tick % schedule.period;
    /* A nonzero count implies a one-shot is not already complete. */
    while (step + 1U < schedule.steps)
    {
        uint32_t duration = frames[clip_frame_index(count,step)].duration_ticks;
        if (phase < duration) break;
        phase -= duration;
        ++step;
    }
    tick = previous_tick;
    for (size_t n = 0U; n < (size_t)required; ++n)
    {
        size_t i = clip_frame_index(count,step);
        bool finished = false;
        /* Prefix preflight proves every emitted tick <= current_tick. */
        tick += (uint64_t)frames[i].duration_ticks - phase;
        phase = 0U;
        if (step + 1U == schedule.steps)
        {
            if (playback == HENKA_SPRITE2D_ONCE) finished = true;
            else step = 0U;
        }
        else ++step;
        i = clip_frame_index(count,step);
        events[n] = (henka_sprite2d_event){tick,frames[i].region_id,i,step >= count,finished};
    }
    return HENKA_SUCCESS;
}


static const henka_animation2d_state_def* animation_state_find(
    const henka_animation2d_graph* graph, uint64_t id)
{
    size_t lo = 0U, hi = graph->state_count;
    while (lo < hi)
    {
        size_t mid = lo + (hi-lo)/2U;
        if (graph->states[mid].id < id) lo = mid+1U;
        else hi = mid;
    }
    return lo < graph->state_count && graph->states[lo].id == id ? &graph->states[lo] : NULL;
}

static bool animation_graph_valid(const henka_animation2d_graph* graph)
{
    size_t total_frames = 0U;
    if (graph == NULL || graph->states == NULL || graph->state_count == 0U ||
        graph->state_count > HENKA_ANIMATION2D_MAX_STATES ||
        graph->transition_count > HENKA_ANIMATION2D_MAX_TRANSITIONS ||
        (graph->transition_count != 0U && graph->transitions == NULL)) return false;
    for (size_t i = 0U; i < graph->state_count; ++i)
    {
        const henka_animation2d_state_def* state = &graph->states[i];
        sprite_clip_schedule schedule;
        if (state->id == 0U || (i != 0U && graph->states[i-1U].id >= state->id) ||
            state->frame_count > HENKA_ANIMATION2D_MAX_TOTAL_FRAMES - total_frames ||
            !clip_schedule(state->frames,state->frame_count,state->playback,&schedule)) return false;
        total_frames += state->frame_count;
    }
    for (size_t i = 0U; i < graph->transition_count; ++i)
    {
        const henka_animation2d_transition* rule = &graph->transitions[i];
        const henka_animation2d_state_def* from = animation_state_find(graph,rule->from_id);
        if (from == NULL || animation_state_find(graph,rule->to_id) == NULL ||
            rule->from_id == rule->to_id || (rule->required_flags & rule->forbidden_flags) != 0U ||
            (rule->require_finished && from->playback != HENKA_SPRITE2D_ONCE)) return false;
    }
    return true;
}

henka_result henka_animation2d_start(const henka_animation2d_graph* graph, uint64_t state_id,
    henka_animation2d_state* out_state, henka_sprite2d_sample* out_sample)
{
    const henka_animation2d_state_def* state;
    henka_sprite2d_sample sample;
    henka_result result;
    if (out_state == NULL || out_sample == NULL || !animation_graph_valid(graph))
        return HENKA_ERROR_INVALID_ARGUMENT;
    state = animation_state_find(graph,state_id);
    if (state == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_sprite2d_sample_clip(state->frames,state->frame_count,state->playback,0U,&sample);
    if (result != HENKA_SUCCESS) return result;
    *out_state = (henka_animation2d_state){state_id,0U};
    *out_sample = sample;
    return HENKA_SUCCESS;
}

henka_result henka_animation2d_step(const henka_animation2d_graph* graph,
    const henka_animation2d_state* state, uint32_t flags, uint64_t delta_ticks,
    henka_sprite2d_event* events, size_t capacity, uint64_t* required_count,
    henka_animation2d_state* out_state, henka_animation2d_step_result* out_result)
{
    const henka_animation2d_state_def* selected;
    const henka_animation2d_transition* best = NULL;
    henka_animation2d_state next;
    henka_animation2d_step_result step = {0};
    henka_sprite2d_sample before;
    henka_result result;
    uint64_t start;
    if (state == NULL || out_state == NULL || out_result == NULL || required_count == NULL ||
        delta_ticks == 0U || (events == NULL && capacity != 0U) || !animation_graph_valid(graph))
        return HENKA_ERROR_INVALID_ARGUMENT;
    selected = animation_state_find(graph,state->state_id);
    if (selected == NULL) return HENKA_ERROR_INVALID_STATE;
    result = henka_sprite2d_sample_clip(selected->frames,selected->frame_count,
        selected->playback,state->elapsed_ticks,&before);
    if (result != HENKA_SUCCESS) return result;
    for (size_t i = 0U; i < graph->transition_count; ++i)
    {
        const henka_animation2d_transition* rule = &graph->transitions[i];
        if (rule->from_id != state->state_id || state->elapsed_ticks < rule->minimum_ticks ||
            (flags & rule->required_flags) != rule->required_flags ||
            (flags & rule->forbidden_flags) != 0U || (rule->require_finished && !before.finished))
            continue;
        if (best == NULL || rule->priority > best->priority) best = rule;
    }
    step.previous_id = state->state_id;
    step.transitioned = best != NULL;
    if (best != NULL) selected = animation_state_find(graph,best->to_id);
    step.current_id = selected->id;
    start = step.transitioned ? 0U : state->elapsed_ticks;
    if (delta_ticks > UINT64_MAX - start) return HENKA_ERROR_NUMERIC_RANGE;
    next = (henka_animation2d_state){selected->id,start+delta_ticks};
    result = henka_sprite2d_sample_clip(selected->frames,selected->frame_count,selected->playback,start,&step.entry);
    if (result != HENKA_SUCCESS) return result;
    result = henka_sprite2d_sample_clip(selected->frames,selected->frame_count,selected->playback,
        next.elapsed_ticks,&step.sample);
    if (result != HENKA_SUCCESS) return result;
    result = henka_sprite2d_clip_events(selected->frames,selected->frame_count,selected->playback,
        start,next.elapsed_ticks,events,capacity,required_count);
    if (result != HENKA_SUCCESS) return result;
    *out_state = next;
    *out_result = step;
    return HENKA_SUCCESS;
}


henka_result henka_scene_apply_sprite2d_sample(henka_scene* scene, henka_entity entity,
    const henka_sprite2d_sample* sample, const henka_animation2d_region_binding* bindings,
    size_t binding_count)
{
    henka_scene_sprite2d sprite;
    henka_result result;
    size_t lo=0U, hi=binding_count;
    if (sample==NULL || sample->region_id==0U || bindings==NULL || binding_count==0U ||
        binding_count>HENKA_ANIMATION2D_MAX_REGIONS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<binding_count;++i)
    {
        henka_sprite2d_quad quad;
        if (!bindings[i].region_id || !bindings[i].texture_key ||
            (i && bindings[i-1U].region_id>=bindings[i].region_id) ||
            henka_sprite2d_build_quad(&bindings[i].region,&quad)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    while (lo<hi)
    {
        size_t mid=lo+(hi-lo)/2U;
        if (bindings[mid].region_id<sample->region_id) lo=mid+1U;
        else hi=mid;
    }
    if (lo==binding_count || bindings[lo].region_id!=sample->region_id)
        return HENKA_ERROR_ASSET_SOURCE;
    result=henka_scene_get_entity_sprite2d(scene,entity,&sprite);
    if (result!=HENKA_SUCCESS) return result;
    sprite.region=bindings[lo].region;
    sprite.texture_key=bindings[lo].texture_key;
    return henka_scene_set_entity_sprite2d(scene,entity,&sprite);
}

static bool light_color_valid(henka_vec3 color)
{
    return color.x>=0 && color.x<=1 && color.y>=0 && color.y<=1 && color.z>=0 && color.z<=1;
}

henka_result henka_light2d_validate(const henka_light2d_frame* f)
{
    if (!f || !light_color_valid(f->ambient) || f->minimum_layer>f->maximum_layer ||
        f->point_count>HENKA_LIGHT2D_MAX_POINTS || f->occluder_count>HENKA_LIGHT2D_MAX_OCCLUDERS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<f->point_count;++i)
    {
        const henka_light2d_point* p=&f->points[i];
        if (!point_valid(p->position) || !isfinite(p->radius) || p->radius<0.001f || p->radius>HENKA_2D_LIMIT ||
            !isfinite(p->intensity) || p->intensity<0 || p->intensity>8 ||
            !light_color_valid(p->color) || p->minimum_layer>p->maximum_layer ||
            !isfinite(f->soft_radius[i]) || f->soft_radius[i]<0 || f->soft_radius[i]>p->radius)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t i=0;i<f->occluder_count;++i)
    {
        const henka_light2d_occluder* o=&f->occluders[i];
        if (!point_valid(o->minimum) || !point_valid(o->maximum) ||
            o->minimum.x>=o->maximum.x || o->minimum.y>=o->maximum.y || !o->mask)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

static bool light_slab(double origin,double direction,double low,double high,double* first,double* last)
{
    if (fabs(direction)<1e-7) return origin>=low && origin<=high;
    const double a=(low-origin)/direction,b=(high-origin)/direction;
    *first=fmax(*first,fmin(a,b));*last=fmin(*last,fmax(a,b));
    return *first<=*last;
}

static bool light_blocked(henka_vec2 origin,henka_vec2 point,const henka_light2d_occluder* o)
{
    double first=0,last=1;
    if (!light_slab(origin.x,(double)point.x-origin.x,o->minimum.x,o->maximum.x,&first,&last) ||
        !light_slab(origin.y,(double)point.y-origin.y,o->minimum.y,o->maximum.y,&first,&last)) return false;
    /* The closed rectangle blocks intersections in the open segment,
     * including a light starting inside it, but not endpoint-only hits. */
    return first<1.0 && last>0.0;
}

static bool light_source_visible(const henka_light2d_frame* f,uint32_t mask,
    henka_vec2 origin,henka_vec2 point)
{
    for (size_t j=0;j<f->occluder_count;++j)
        if ((mask&f->occluders[j].mask) && light_blocked(origin,point,&f->occluders[j]))
            return false;
    return true;
}

static double light_visibility(const henka_light2d_frame* f,size_t i,henka_vec2 point,double distance)
{
    const henka_light2d_point* p=&f->points[i];
    const double radius=f->soft_radius[i];
    if (!p->shadow_mask || !f->occluder_count) return 1.0;
    if (radius==0) return light_source_visible(f,p->shadow_mask,p->position,point)?1.0:0.0;
    const double x=distance>1e-7? -((double)point.y-p->position.y)/distance:0.0;
    const double y=distance>1e-7? ((double)point.x-p->position.x)/distance:1.0;
    unsigned visible=0;
    for (int sample=-2;sample<=2;++sample)
    {
        const double offset=0.5*sample*radius;
        const henka_vec2 origin={(float)(p->position.x+x*offset),(float)(p->position.y+y*offset)};
        if (light_source_visible(f,p->shadow_mask,origin,point)) ++visible;
    }
    return visible/5.0;
}

henka_result henka_light2d_evaluate(const henka_light2d_frame* f,henka_vec2 point,
    int32_t layer,henka_vec3* multiplier)
{
    if (!multiplier || !point_valid(point) || henka_light2d_validate(f)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_vec3 sum={1,1,1};
    if (layer>=f->minimum_layer && layer<=f->maximum_layer)
    {
        sum=f->ambient;
        for (size_t i=0;i<f->point_count;++i)
        {
            const henka_light2d_point* p=&f->points[i];
            if (layer<p->minimum_layer || layer>p->maximum_layer || p->intensity==0) continue;
            const double distance=hypot((double)point.x-p->position.x,(double)point.y-p->position.y);
            if (distance>=p->radius) continue;
            const double visibility=light_visibility(f,i,point,distance);
            const double f0=1.0-distance/p->radius;
            const float strength=(float)(p->intensity*f0*f0*visibility);
            sum.x+=p->color.x*strength;sum.y+=p->color.y*strength;sum.z+=p->color.z*strength;
        }
    }
    *multiplier=sum;return HENKA_SUCCESS;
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

typedef struct repeat_range { int64_t first,last; } repeat_range;

static bool repeat_axis(double lo,double hi,double view_lo,double view_hi,bool repeat,repeat_range* out)
{
    if (!(hi>lo)) return false;
    if (!repeat)
    {
        *out=(repeat_range){0,(hi<view_lo || lo>view_hi)?-1:0};
        return true;
    }
    const double period=hi-lo;
    const double first=ceil((view_lo-hi)/period),last=floor((view_hi-lo)/period);
    /* Keep index arithmetic exact in binary64. */
    if (!isfinite(first) || !isfinite(last) || fabs(first)>4503599627370495.0 ||
        fabs(last)>4503599627370495.0) return false;
    *out=(repeat_range){(int64_t)first,(int64_t)last};
    return true;
}

static bool repeat_candidate(const henka_sprite2d_item* source,double width,double height,
    int64_t x,int64_t y,henka_sprite2d_item* out)
{
    henka_sprite2d_item item=*source;
    const double px=source->world.position.x+(double)x*width;
    const double py=source->world.position.y+(double)y*height;
    if (!bounded(px) || !bounded(py)) return false;
    item.world.position.x=(float)px;item.world.position.y=(float)py;
    /* Reject positions whose float representation would break the lattice. */
    if (fabs(item.world.position.x-px)>width*0.001 || fabs(item.world.position.y-py)>height*0.001 ||
        henka_sprite2d_validate_item(&item)!=HENKA_SUCCESS) return false;
    *out=item;return true;
}

henka_result henka_sprite2d_repeat(const henka_camera* camera,const henka_sprite2d_item* source,
    bool repeat_x,bool repeat_y,henka_sprite2d_item* copies,size_t capacity,size_t* required)
{
    if (!pose_valid(camera) || !source || !required || (!copies && capacity) ||
        (!repeat_x && !repeat_y) || capacity>HENKA_SPRITE2D_MAX_REPEAT_COPIES ||
        henka_sprite2d_validate_item(source)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene2d_transform planar;
    henka_sprite2d_quad quad;
    if (henka_scene2d_transform_decode(&source->world,&planar)!=HENKA_SUCCESS ||
        planar.rotation_radians!=0 || henka_sprite2d_build_quad(&source->region,&quad)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const double depth=camera->position.z-(double)planar.depth;
    if (!source->visible || source->tint.w==0 || depth<camera->near_plane || depth>camera->far_plane)
    { *required=0;return HENKA_SUCCESS; }
    const double left=planar.position.x+(double)quad.position[0].x*planar.scale.x;
    const double right=planar.position.x+(double)quad.position[1].x*planar.scale.x;
    const double bottom=planar.position.y+(double)quad.position[0].y*planar.scale.y;
    const double top=planar.position.y+(double)quad.position[2].y*planar.scale.y;
    const double half_y=camera->orthographic_height*0.5,half_x=half_y*camera->aspect_ratio;
    repeat_range x,y;
    if (!repeat_axis(left,right,camera->position.x-half_x,camera->position.x+half_x,repeat_x,&x) ||
        !repeat_axis(bottom,top,camera->position.y-half_y,camera->position.y+half_y,repeat_y,&y))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (x.first>x.last || y.first>y.last) { *required=0;return HENKA_SUCCESS; }
    const uint64_t nx=(uint64_t)(x.last-x.first)+1U,ny=(uint64_t)(y.last-y.first)+1U;
    const bool contains_original=x.first<=0 && x.last>=0 && y.first<=0 && y.last>=0;
    if (nx>SIZE_MAX/ny) return HENKA_ERROR_LIMIT;
    const size_t needed=(size_t)(nx*ny)-(contains_original?1U:0U);
    if (needed>HENKA_SPRITE2D_MAX_REPEAT_COPIES || (copies && capacity<needed))
    { *required=needed;return HENKA_ERROR_LIMIT; }
    for (unsigned pass=0;pass<(copies?2U:1U);++pass)
    {
        size_t at=0;
        for (int64_t j=y.first;j<=y.last;++j)
            for (int64_t i=x.first;i<=x.last;++i)
            {
                if (!i && !j) continue;
                henka_sprite2d_item next;
                if (!repeat_candidate(source,right-left,top-bottom,i,j,&next))
                    return HENKA_ERROR_NUMERIC_RANGE;
                if (pass) copies[at]=next;
                ++at;
            }
    }
    *required=needed;return HENKA_SUCCESS;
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

/* Match the two triangles emitted by the sprite renderer. Double precision
 * avoids float overflow/cancellation in the edge tests. Degenerate triangles
 * have no geometric area and cannot be selected. */
static double pick_edge(henka_vec3 a,henka_vec3 b,double x,double y)
{
    return ((double)b.x-a.x)*(y-a.y)-((double)b.y-a.y)*(x-a.x);
}
static bool pick_triangle(henka_vec3 a,henka_vec3 b,henka_vec3 c,double x,double y)
{
    const double area=pick_edge(a,b,c.x,c.y);
    const double ab=pick_edge(a,b,x,y),bc=pick_edge(b,c,x,y),ca=pick_edge(c,a,x,y);
    return (area>0.0 && ab>=0.0 && bc>=0.0 && ca>=0.0) ||
        (area<0.0 && ab<=0.0 && bc<=0.0 && ca<=0.0);
}
henka_result henka_sprite2d_pick(const henka_camera* c,henka_camera2d_viewport v,
    henka_vec2 screen,const henka_sprite2d_draw* draws,size_t count,size_t* out_draw_index)
{
    size_t hit=SIZE_MAX;
    if (!view_valid(c,v) || !isfinite(screen.x) || !isfinite(screen.y) || !out_draw_index ||
        count>HENKA_SPRITE2D_MAX_DRAWS || (count && !draws)) return HENKA_ERROR_INVALID_ARGUMENT;
    const bool inside=screen.x>=0.0f && screen.y>=0.0f &&
        screen.x<(float)v.width && screen.y<(float)v.height;
    const double scale=scale_of(c,v);
    const double x=c->position.x+((double)screen.x-v.width*0.5)/scale;
    const double y=c->position.y-((double)screen.y-v.height*0.5)/scale;
    for (size_t i=0U;i<count;++i)
    {
        const henka_sprite2d_draw* d=&draws[i];
        if (!d->entity_id) return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0U;j<4U;++j)
            if (!bounded(d->vertices[j].position.x) || !bounded(d->vertices[j].position.y))
                return HENKA_ERROR_INVALID_ARGUMENT;
        if (inside && (pick_triangle(d->vertices[0].position,d->vertices[1].position,d->vertices[2].position,x,y) ||
            pick_triangle(d->vertices[0].position,d->vertices[2].position,d->vertices[3].position,x,y))) hit=i;
    }
    *out_draw_index=hit;
    return HENKA_SUCCESS;
}

henka_result henka_scene_pick_sprite2d(const henka_scene* scene,henka_camera2d_viewport v,
    henka_vec2 screen,henka_sprite2d_item* items,henka_sprite2d_draw* draws,
    henka_sprite2d_batch* batches,size_t capacity,size_t* required_count,henka_entity* out_entity)
{
    henka_camera camera;
    size_t count=SIZE_MAX,draw_count,batch_count,hit;
    if (!scene || !required_count || !out_entity || (const void*)required_count==(const void*)out_entity ||
        capacity>HENKA_SPRITE2D_MAX_DRAWS || (capacity && (!items || !draws || !batches)) ||
        !isfinite(screen.x) || !isfinite(screen.y)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_scene_get_camera(scene,&camera);
    if (r!=HENKA_SUCCESS) return r;
    if (!view_valid(&camera,v)) return HENKA_ERROR_INVALID_ARGUMENT;
    r=henka_scene_collect_sprite2d(scene,capacity?items:NULL,capacity,&count);
    if (r!=HENKA_SUCCESS && r!=HENKA_ERROR_LIMIT) return r;
    if (r==HENKA_ERROR_LIMIT || count>capacity)
    {
        /* Collect may return LIMIT before measuring a scene over its absolute
         * sprite limit. Do not read count unless it was initialized. */
        if (count<=HENKA_SPRITE2D_MAX_DRAWS) *required_count=count;
        return HENKA_ERROR_LIMIT;
    }
    r=henka_sprite2d_prepare(&camera,v,items,count,draws,batches,capacity,&draw_count,&batch_count);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_sprite2d_pick(&camera,v,screen,draws,draw_count,&hit);
    if (r!=HENKA_SUCCESS) return r;
    *required_count=count;
    *out_entity=hit==SIZE_MAX?HENKA_INVALID_ENTITY:draws[hit].entity_id;
    return HENKA_SUCCESS;
}

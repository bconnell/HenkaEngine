#include <henka/camera_path.h>
#include <henka/memory.h>

#include <math.h>
#include <stdint.h>
#include <string.h>

struct henka_camera_path
{
    size_t count;
    henka_camera_path_key* keys;
};

static void apply_key(const henka_camera_path_key* key, henka_camera* camera)
{
    camera->position = key->position;
    camera->yaw_radians = key->yaw_radians;
    camera->pitch_radians = key->pitch_radians;
    camera->roll_radians = key->roll_radians;
}

henka_result henka_camera_path_create(const henka_camera_path_key* keys,
    size_t count, henka_camera_path** out_path)
{
    if (keys == NULL || count == 0 || out_path == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (count > SIZE_MAX / sizeof(*keys))
        return HENKA_ERROR_NUMERIC_RANGE;
    for (size_t i = 0; i < count; ++i)
    {
        const henka_camera_path_key* key = &keys[i];
        henka_camera validation = henka_camera_create_perspective(1.0f, 1.0f, 0.1f, 100.0f);
        if (!isfinite(key->seconds) ||
            (i == 0 ? key->seconds != 0.0 : key->seconds <= keys[i - 1].seconds) ||
            (key->outgoing != HENKA_CAMERA_PATH_LINEAR &&
             key->outgoing != HENKA_CAMERA_PATH_EASE_IN_OUT &&
             key->outgoing != HENKA_CAMERA_PATH_CONTINUOUS))
            return HENKA_ERROR_INVALID_ARGUMENT;
        apply_key(key, &validation);
        if (!henka_camera_is_valid(&validation)) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_camera_path* candidate = henka_malloc(sizeof(*candidate));
    if (candidate == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    candidate->keys = henka_malloc(count * sizeof(*keys));
    if (candidate->keys == NULL)
    {
        henka_free(candidate);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memcpy(candidate->keys, keys, count * sizeof(*keys));
    candidate->count = count;
    *out_path = candidate;
    return HENKA_SUCCESS;
}

void henka_camera_path_destroy(henka_camera_path* path)
{
    if (path == NULL) return;
    henka_free(path->keys);
    henka_free(path);
}

static float blend(float a, float b, double u)
{
    return (float)((1.0 - u) * (double)a + u * (double)b);
}

static const double camera_path_turn=6.283185307179586476925286766559;
/* A rounded period multiplied by many revolutions loses the orientation.
 * Let the math library reduce large arguments as it does for the view axes. */
static double principal_angle(float angle)
{
    const double value = (double)angle;
    if (fabs(value) <= 0.5 * camera_path_turn)
        return value;
    return atan2(sin(value), cos(value));
}

static double angular_delta(double start, float end)
{
    return remainder(principal_angle(end) - start, camera_path_turn);
}

static float arc(float a, float b, double u)
{
    const double start = principal_angle(a);
    return (float)(start + u * angular_delta(start, b));
}

/* Position/pitch use direct differences; yaw/roll use the same shortest
 * angular arcs as legacy segments. A local monotone Hermite tangent is a
 * weighted harmonic mean of adjacent secants, or zero at a sign reversal.
 * No global spline solve, overshoot, key alteration or per-sample allocation. */
static double channel_value(const henka_camera_path_key* key,size_t channel)
{
    switch(channel)
    {
        case 0U:return key->position.x;
        case 1U:return key->position.y;
        case 2U:return key->position.z;
        case 3U:return principal_angle(key->yaw_radians);
        case 4U:return key->pitch_radians;
        default:return principal_angle(key->roll_radians);
    }
}
static double channel_delta(const henka_camera_path_key* a,const henka_camera_path_key* b,size_t channel)
{
    if(channel==3U)return angular_delta(principal_angle(a->yaw_radians),b->yaw_radians);
    if(channel==5U)return angular_delta(principal_angle(a->roll_radians),b->roll_radians);
    return channel_value(b,channel)-channel_value(a,channel);
}
static double continuous_tangent(const henka_camera_path* path,size_t at,size_t channel)
{
    if(at==0U || at==path->count-1U)return 0.0;
    const henka_camera_path_key* a=&path->keys[at-1U];
    const henka_camera_path_key* b=&path->keys[at];
    const henka_camera_path_key* c=&path->keys[at+1U];
    if(a->outgoing!=HENKA_CAMERA_PATH_CONTINUOUS || b->outgoing!=HENKA_CAMERA_PATH_CONTINUOUS)return 0.0;
    const double h0=b->seconds-a->seconds,h1=c->seconds-b->seconds;
    const double d0=channel_delta(a,b,channel)/h0,d1=channel_delta(b,c,channel)/h1;
    if(!isfinite(d0)||!isfinite(d1))return NAN;
    if(d0==0.0 || d1==0.0 || (d0<0.0)!=(d1<0.0))return 0.0;
    /* Normalize both interval lengths and secants before the harmonic mean
     * so widely spaced valid time keys cannot overflow the weights. */
    const double size=fmax(h0,h1),r0=h0/size,r1=h1/size;
    const double w=(2.0*r1+r0)/(3.0*(r0+r1));
    const double d=fmin(fabs(d0),fabs(d1));
    const double magnitude=d/(w*(d/fabs(d0))+(1.0-w)*(d/fabs(d1)));
    return copysign(magnitude,d0);
}
static bool continuous_channels(const henka_camera_path* path,size_t low,double u,bool derivative,double values[6])
{
    const henka_camera_path_key* a=&path->keys[low];
    const henka_camera_path_key* b=&path->keys[low+1U];
    const double duration=b->seconds-a->seconds;
    for(size_t channel=0U;channel<6U;++channel)
    {
        const double delta=channel_delta(a,b,channel);
        const double m0=continuous_tangent(path,low,channel),m1=continuous_tangent(path,low+1U,channel);
        if(!isfinite(m0)||!isfinite(m1))return false;
        double value=0.0;
        if(derivative)
            value=6.0*u*(1.0-u)*(delta/duration)+(1.0-u)*(1.0-3.0*u)*m0+u*(3.0*u-2.0)*m1;
        else
        {
            const double offset=u*u*(3.0-2.0*u)*delta+u*(1.0-u)*(1.0-u)*(duration*m0)-u*u*(1.0-u)*(duration*m1);
            if(!isfinite(offset))return false;
            value=channel_value(a,channel)+offset;
        }
        if(!isfinite(value))return false;
        values[channel]=value;
    }
    return true;
}

/* Caller admits strictly interior elapsed and at least two keys. Exact
 * interior keys belong to the outgoing interval for pose and derivative. */
static size_t segment_at(const henka_camera_path* path,double seconds)
{
    size_t low=0U,high=path->count-1U;
    while(high-low>1U)
    {
        const size_t mid=low+(high-low)/2U;
        if(seconds<path->keys[mid].seconds)high=mid;
        else low=mid;
    }
    return low;
}

henka_result henka_camera_path_sample(const henka_camera_path* path,
    double seconds, henka_camera* camera)
{
    if (path == NULL || !isfinite(seconds) || !henka_camera_is_valid(camera))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera candidate = *camera;
    const henka_camera_path_key* keys = path->keys;
    size_t low = 0, high = path->count - 1;
    if (seconds <= keys[low].seconds)
        apply_key(&keys[low], &candidate);
    else if (seconds >= keys[high].seconds)
        apply_key(&keys[high], &candidate);
    else
    {
        low=segment_at(path,seconds);
        const henka_camera_path_key* a=&keys[low];
        const henka_camera_path_key* b=&keys[low+1U];
        if (seconds == a->seconds)
            apply_key(a, &candidate);
        else
        {
            double u = (seconds - a->seconds) / (b->seconds - a->seconds);
            if(a->outgoing==HENKA_CAMERA_PATH_CONTINUOUS)
            {
                double v[6];
                if(!continuous_channels(path,low,u,false,v))return HENKA_ERROR_NUMERIC_RANGE;
                candidate.position=(henka_vec3){(float)v[0],(float)v[1],(float)v[2]};
                candidate.yaw_radians=(float)v[3];candidate.pitch_radians=(float)v[4];candidate.roll_radians=(float)v[5];
            }
            else
            {
                if (a->outgoing == HENKA_CAMERA_PATH_EASE_IN_OUT)
                    u = u * u * (3.0 - 2.0 * u);
                candidate.position = (henka_vec3){
                    blend(a->position.x, b->position.x, u),
                    blend(a->position.y, b->position.y, u),
                    blend(a->position.z, b->position.z, u)};
                candidate.yaw_radians = arc(a->yaw_radians, b->yaw_radians, u);
                candidate.pitch_radians = blend(a->pitch_radians, b->pitch_radians, u);
                candidate.roll_radians = arc(a->roll_radians, b->roll_radians, u);
            }
        }
    }
    if (!henka_camera_is_valid(&candidate)) return HENKA_ERROR_NUMERIC_RANGE;
    *camera = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_camera_path_sample_motion(const henka_camera_path* path,
    double seconds,henka_camera_path_motion* out)
{
    if(!path || !out || !isfinite(seconds))return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera_path_motion motion={0};
    if(path->count>1U && seconds>path->keys[0].seconds &&
        seconds<path->keys[path->count-1U].seconds)
    {
        const size_t low=segment_at(path,seconds);
        const henka_camera_path_key* a=&path->keys[low];
        const henka_camera_path_key* b=&path->keys[low+1U];
        const double duration=b->seconds-a->seconds;
        const double u=(seconds-a->seconds)/duration;
        if(a->outgoing==HENKA_CAMERA_PATH_CONTINUOUS)
        {
            double v[6];
            if(!continuous_channels(path,low,u,true,v))return HENKA_ERROR_NUMERIC_RANGE;
            motion=(henka_camera_path_motion){v[0],v[1],v[2],v[3],v[4],v[5]};
        }
        else
        {
            const double factor=a->outgoing==HENKA_CAMERA_PATH_EASE_IN_OUT?6.0*u*(1.0-u):1.0;
            motion.x=(((double)b->position.x-a->position.x)*factor)/duration;
            motion.y=(((double)b->position.y-a->position.y)*factor)/duration;
            motion.z=(((double)b->position.z-a->position.z)*factor)/duration;
            motion.yaw_radians_per_second=angular_delta(principal_angle(a->yaw_radians), b->yaw_radians)*factor/duration;
            motion.pitch_radians_per_second=((double)b->pitch_radians-a->pitch_radians)*factor/duration;
            motion.roll_radians_per_second=angular_delta(principal_angle(a->roll_radians), b->roll_radians)*factor/duration;
        }
        if(!isfinite(motion.x)||!isfinite(motion.y)||!isfinite(motion.z)||
            !isfinite(motion.yaw_radians_per_second)||!isfinite(motion.pitch_radians_per_second)||
            !isfinite(motion.roll_radians_per_second))return HENKA_ERROR_NUMERIC_RANGE;
    }
    *out=motion;return HENKA_SUCCESS;
}

henka_result henka_camera_path_apply(const henka_camera_path* path,
    double seconds, henka_scene* scene)
{
    henka_camera candidate;
    henka_result result = henka_scene_get_camera(scene, &candidate);
    if (result != HENKA_SUCCESS) return result;
    result = henka_camera_path_sample(path, seconds, &candidate);
    if (result != HENKA_SUCCESS) return result;
    return henka_scene_set_camera(scene, &candidate);
}

struct henka_camera_path_player
{
    const henka_camera_path* path;
    henka_scene* scene;
    henka_camera original;
    henka_camera expected;
    henka_camera_path_pose_filter filter;
    const void* filter_context;
    henka_camera_path_pose pending_pose;
    double pending_elapsed;
    double pending_carry;
    double elapsed_carry;
    bool pending;
    double elapsed;
    double duration;
    henka_camera_path_player_state state;
};

static bool same_pose(const henka_camera* a, const henka_camera* b)
{
    return a->position.x == b->position.x && a->position.y == b->position.y &&
        a->position.z == b->position.z && a->yaw_radians == b->yaw_radians &&
        a->pitch_radians == b->pitch_radians && a->roll_radians == b->roll_radians;
}

static bool player_active(const henka_camera_path_player* player)
{
    return player != NULL && (player->state == HENKA_CAMERA_PATH_PLAYING ||
        player->state == HENKA_CAMERA_PATH_PAUSED || player->state == HENKA_CAMERA_PATH_COMPLETED);
}

static henka_result active_camera(const henka_camera_path_player* player, henka_camera* camera)
{
    if (!player_active(player)) return HENKA_ERROR_INVALID_STATE;
    const henka_result result = henka_scene_get_camera(player->scene, camera);
    if (result != HENKA_SUCCESS) return result;
    if (!same_pose(camera, &player->expected)) return HENKA_ERROR_INVALID_STATE;
    return HENKA_SUCCESS;
}

static henka_camera_path_pose camera_pose(henka_camera camera)
{
    return (henka_camera_path_pose){camera.position,camera.yaw_radians,camera.pitch_radians,camera.roll_radians};
}
static void set_pose(henka_camera* camera,henka_camera_path_pose pose)
{
    camera->position=pose.position;
    camera->yaw_radians=pose.yaw_radians;
    camera->pitch_radians=pose.pitch_radians;
    camera->roll_radians=pose.roll_radians;
}
static henka_result filter_camera_pose(henka_camera_path_pose_filter filter,const void* context,
    double elapsed,henka_camera* camera)
{
    if(filter==NULL)return HENKA_SUCCESS;
    henka_camera_path_pose pose=camera_pose(*camera);
    henka_result result=filter(context,elapsed,camera,&pose);
    if(result!=HENKA_SUCCESS)return result;
    henka_camera candidate=*camera;
    set_pose(&candidate,pose);
    if(!henka_camera_is_valid(&candidate))return HENKA_ERROR_INVALID_ARGUMENT;
    *camera=candidate;return HENKA_SUCCESS;
}
static henka_result begin_player(const henka_camera_path* path,henka_scene* scene,
    henka_camera_path_pose_filter filter,const void* context,henka_camera_path_player** out_player)
{
    if (path == NULL || scene == NULL || out_player == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera original;
    henka_result result = henka_scene_get_camera(scene, &original);
    if (result != HENKA_SUCCESS) return result;
    henka_camera candidate = original;
    result = henka_camera_path_sample(path, 0, &candidate);
    if(result==HENKA_SUCCESS)result=filter_camera_pose(filter,context,0,&candidate);
    if (result != HENKA_SUCCESS) return result;
    if(filter)
    {
        henka_camera current={0};
        result=henka_scene_get_camera(scene,&current);
        if(result!=HENKA_SUCCESS)return result;
        if(!same_pose(&current,&original))return HENKA_ERROR_INVALID_STATE;
        set_pose(&current,camera_pose(candidate));
        candidate=current;
    }
    henka_camera_path_player* player = henka_malloc(sizeof(*player));
    if (player == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    result = henka_scene_set_camera(scene, &candidate);
    if (result != HENKA_SUCCESS)
    {
        henka_free(player);
        return result;
    }
    player->path = path;
    player->scene = scene;
    player->original = original;
    player->expected = candidate;
    player->filter=filter;
    player->filter_context=context;
    player->pending=false;
    player->pending_pose=(henka_camera_path_pose){0};
    player->pending_elapsed=0;
    player->pending_carry=0;
    player->elapsed_carry=0;
    player->elapsed = 0;
    player->duration = path->keys[path->count - 1].seconds;
    player->state = player->duration == 0 ? HENKA_CAMERA_PATH_COMPLETED : HENKA_CAMERA_PATH_PLAYING;
    *out_player = player;
    return HENKA_SUCCESS;
}

henka_result henka_camera_path_player_begin(const henka_camera_path* path,
    henka_scene* scene,henka_camera_path_player** out_player)
{
    return begin_player(path,scene,NULL,NULL,out_player);
}
henka_result henka_camera_path_player_begin_filtered(const henka_camera_path* path,
    henka_scene* scene,henka_camera_path_pose_filter filter,const void* context,
    henka_camera_path_player** out_player)
{
    if(!filter)return HENKA_ERROR_INVALID_ARGUMENT;
    return begin_player(path,scene,filter,context,out_player);
}

henka_result henka_camera_path_player_get(const henka_camera_path_player* player,
    henka_camera_path_player_state* state, double* elapsed, double* duration)
{
    if (player == NULL || state == NULL || elapsed == NULL || duration == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *state = player->state;
    *elapsed = player->elapsed;
    *duration = player->duration;
    return HENKA_SUCCESS;
}

henka_result henka_camera_path_player_validate_pose(const henka_camera_path_player* player)
{
    henka_camera camera={0};
    return active_camera(player,&camera);
}

henka_result henka_camera_path_player_prepare_advance(henka_camera_path_player* player,
    double delta_seconds,henka_camera* out_camera,double* out_elapsed)
{
    if(player==NULL||!out_camera||!out_elapsed||!isfinite(delta_seconds)||delta_seconds<0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(player->state!=HENKA_CAMERA_PATH_PLAYING||player->pending)return HENKA_ERROR_INVALID_STATE;
    henka_camera candidate;
    henka_result result=active_camera(player,&candidate);
    if(result!=HENKA_SUCCESS)return result;
    const double remaining=player->duration-player->elapsed;
    /* Keep lost low bits across committed steps. A zero-duration preview
     * never consumes the remainder, and no epsilon advances a cut early. */
    double elapsed=player->elapsed;
    double carry=player->elapsed_carry;
    if (delta_seconds>=remaining)
    {
        elapsed=player->duration;
        carry=0.0;
    }
    else if (delta_seconds>0.0)
    {
        const double increment=delta_seconds+carry;
        const double sum=elapsed+increment;
        if (sum>elapsed)
        {
            carry=increment-(sum-elapsed);
            elapsed=fmin(sum,player->duration);
        }
        else carry=increment;
    }
    result=henka_camera_path_sample(player->path,elapsed,&candidate);
    if(result==HENKA_SUCCESS)result=filter_camera_pose(player->filter,player->filter_context,elapsed,&candidate);
    if(result!=HENKA_SUCCESS)return result;
    if(player->filter)
    {
        henka_camera current={0};
        result=active_camera(player,&current);
        if(result!=HENKA_SUCCESS)return result;
        set_pose(&current,camera_pose(candidate));
        if(!henka_camera_is_valid(&current))return HENKA_ERROR_INVALID_ARGUMENT;
        candidate=current;
    }
    player->pending_pose=camera_pose(candidate);
    player->pending_elapsed=elapsed;
    player->pending_carry=carry;
    player->pending=true;
    *out_camera=candidate;*out_elapsed=elapsed;
    return HENKA_SUCCESS;
}
henka_result henka_camera_path_player_commit_advance(henka_camera_path_player* player)
{
    if(!player)return HENKA_ERROR_INVALID_ARGUMENT;
    if(player->state!=HENKA_CAMERA_PATH_PLAYING||!player->pending)return HENKA_ERROR_INVALID_STATE;
    henka_camera candidate={0};
    henka_result result=active_camera(player,&candidate);
    if(result!=HENKA_SUCCESS)return result;
    set_pose(&candidate,player->pending_pose);
    result=henka_scene_set_camera(player->scene,&candidate);
    if(result!=HENKA_SUCCESS)return result;
    player->expected=candidate;
    player->elapsed=player->pending_elapsed;
    player->elapsed_carry=player->pending_carry;
    player->pending=false;
    if(player->elapsed==player->duration)player->state=HENKA_CAMERA_PATH_COMPLETED;
    return HENKA_SUCCESS;
}
henka_result henka_camera_path_player_discard_advance(henka_camera_path_player* player)
{
    if(!player)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!player->pending)return HENKA_ERROR_INVALID_STATE;
    player->pending=false;
    return HENKA_SUCCESS;
}
henka_result henka_camera_path_player_advance(henka_camera_path_player* player,double delta_seconds)
{
    henka_camera candidate={0};double elapsed=0;
    henka_result result=henka_camera_path_player_prepare_advance(player,delta_seconds,&candidate,&elapsed);
    if(result!=HENKA_SUCCESS)return result;
    result=henka_camera_path_player_commit_advance(player);
    if(result!=HENKA_SUCCESS)(void)henka_camera_path_player_discard_advance(player);
    return result;
}

henka_result henka_camera_path_player_pause(henka_camera_path_player* player, bool paused)
{
    if (player == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (player->pending || (player->state != HENKA_CAMERA_PATH_PLAYING && player->state != HENKA_CAMERA_PATH_PAUSED))
        return HENKA_ERROR_INVALID_STATE;
    henka_camera current;
    const henka_result result = active_camera(player, &current);
    if (result != HENKA_SUCCESS) return result;
    player->state = paused ? HENKA_CAMERA_PATH_PAUSED : HENKA_CAMERA_PATH_PLAYING;
    return HENKA_SUCCESS;
}

henka_result henka_camera_path_player_cancel(henka_camera_path_player* player)
{
    if (player == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera candidate;
    henka_result result = active_camera(player, &candidate);
    if (result != HENKA_SUCCESS) return result;
    candidate.position = player->original.position;
    candidate.yaw_radians = player->original.yaw_radians;
    candidate.pitch_radians = player->original.pitch_radians;
    candidate.roll_radians = player->original.roll_radians;
    result = henka_scene_set_camera(player->scene, &candidate);
    if (result != HENKA_SUCCESS) return result;
    player->pending=false;
    player->state = HENKA_CAMERA_PATH_CANCELLED;
    return HENKA_SUCCESS;
}

henka_result henka_camera_path_player_commit(henka_camera_path_player* player)
{
    if (player == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (player->state != HENKA_CAMERA_PATH_COMPLETED) return HENKA_ERROR_INVALID_STATE;
    henka_camera current;
    const henka_result result = active_camera(player, &current);
    if (result != HENKA_SUCCESS) return result;
    player->state = HENKA_CAMERA_PATH_COMMITTED;
    return HENKA_SUCCESS;
}

henka_result henka_camera_path_player_abandon(henka_camera_path_player* player)
{
    if (!player_active(player)) return HENKA_ERROR_INVALID_STATE;
    player->pending=false;
    player->state = HENKA_CAMERA_PATH_ABANDONED;
    return HENKA_SUCCESS;
}

henka_result henka_camera_path_player_destroy(henka_camera_path_player* player)
{
    if (player_active(player)) return HENKA_ERROR_INVALID_STATE;
    henka_free(player);
    return HENKA_SUCCESS;
}

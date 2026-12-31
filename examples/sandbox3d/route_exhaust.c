#include "route_exhaust.h"

#include <math.h>

static bool finite_vec(plume_vec3 v)
{
    return isfinite(v.x)&&isfinite(v.y)&&isfinite(v.z);
}

static plume_vec3 vector(henka_vec3 v)
{
    return (plume_vec3){v.x,v.y,v.z};
}

bool route_exhaust_initialize(const route_exhaust_config* config,const sandbox3d_route_visual_rig* rig,
    vehicle_exhaust_state initial_thermal,plume_particle* storage,size_t storage_count,
    route_exhaust_runtime* out)
{
    if(!config||!rig||!out||out->rig||!finite_vec(config->wind))return false;
    sandbox3d_route_point_motion first={0};
    if(sandbox3d_route_visual_rig_sample_point_motion(rig,config->local_outlet,
        config->local_axis,0.0,&first)!=HENKA_SUCCESS)return false;
    /* Reuse the authoritative physics validation; never mutate the explicit
     * carried-in wall temperature during preflight. */
    vehicle_exhaust_state probe=initial_thermal;
    vehicle_exhaust_input off={false,0,0,0,1,0,config->plume.fixed_tick_seconds};
    vehicle_exhaust_output checked={0};
    if(!vehicle_exhaust_step(&config->vehicle,&config->atmosphere,&off,&probe,&checked))return false;
    route_exhaust_runtime candidate={0};
    if(!plume_stream_initialize(&config->plume,storage,storage_count,&candidate.plume))return false;
    candidate.config=*config;
    candidate.rig=rig;
    candidate.thermal=initial_thermal;
    candidate.previous_root_speed=first.root_speed;
    *out=candidate;
    return true;
}

bool route_exhaust_tick(route_exhaust_runtime* runtime,bool ignition,double gear_ratio,double road_grade_radians,
    vehicle_exhaust_output* out,sandbox3d_route_point_motion* outlet)
{
    if(!runtime||!out||!outlet||!runtime->rig||runtime->completed_ticks==UINT64_MAX||
        !isfinite(gear_ratio)||gear_ratio<=0.0||!isfinite(road_grade_radians))return false;
    const route_exhaust_config* config=&runtime->config;
    const uint64_t next=runtime->completed_ticks+1U;
    const double dt=config->plume.fixed_tick_seconds;
    double start=(double)runtime->completed_ticks*dt,end=(double)next*dt;
    if(runtime->clock.total_ticks &&
        (!route_clock_sample(&runtime->clock,runtime->completed_ticks,&start) ||
         !route_clock_sample(&runtime->clock,next,&end) || dt!=runtime->clock.step_seconds))return false;
    if(!isfinite(start)||!isfinite(end)||end<=start)return false;
    if(!isfinite(runtime->previous_root_speed)||runtime->previous_root_speed<0.0)return false;
    sandbox3d_route_point_motion motion={0};
    if(sandbox3d_route_visual_rig_sample_point_motion(runtime->rig,config->local_outlet,
        config->local_axis,end,&motion)!=HENKA_SUCCESS)return false;

    const sandbox3d_route_motion_vec3 velocity=motion.root_velocity;
    const double speed=motion.root_speed;
    /* Wind relative to the direction of travel, not camera gaze or the
     * physical direction of the exhaust jet. */
    const double headwind=speed>0.0?-(config->wind.x*(velocity.x/speed)+
        config->wind.y*(velocity.y/speed)+config->wind.z*(velocity.z/speed)):0.0;
    vehicle_exhaust_input input={ignition,speed,(speed-runtime->previous_root_speed)/dt,
        road_grade_radians,gear_ratio,headwind,dt};
    vehicle_exhaust_state thermal=runtime->thermal;
    vehicle_exhaust_output output={0};
    if(!vehicle_exhaust_step(&config->vehicle,&config->atmosphere,&input,&thermal,&output))return false;
    plume_vec3 axis=vector(motion.direction);
    const double norm=hypot(hypot(axis.x,axis.y),axis.z);
    if(!isfinite(norm)||norm<=0.0)return false;
    axis=(plume_vec3){axis.x/norm,axis.y/norm,axis.z/norm};
    const plume_vec3 emitter={motion.point_velocity.x,motion.point_velocity.y,motion.point_velocity.z};
    /* The plume performs an atomic active-buffer swap only after every
     * parcel and emission is valid. Commit the clock and thermal state only
     * after that succeeds; there is no failure path after publication. */
    if(!plume_stream_tick_moving(&runtime->plume,&config->atmosphere,&output.source,
        vector(motion.position),axis,emitter,config->wind))return false;
    runtime->thermal=thermal;
    runtime->completed_ticks=next;
    runtime->previous_root_speed=speed;
    if(output.unmet_wheel_force_n>0.0)
    {
        ++runtime->unmet_wheel_ticks;
        runtime->max_unmet_wheel_force_n=fmax(runtime->max_unmet_wheel_force_n,output.unmet_wheel_force_n);
    }
    *out=output;
    *outlet=motion;
    return true;
}


bool route_exhaust_prepare_timed_config(const route_exhaust_config* requested,double duration,
    route_exhaust_config* actual,route_clock* clock)
{
    if(!requested||!actual||!clock)return false;
    route_clock candidate={0};
    if(!route_clock_create(duration,requested->plume.fixed_tick_seconds,&candidate))return false;
    const route_exhaust_config revised={requested->vehicle,requested->atmosphere,requested->plume,
        requested->local_outlet,requested->local_axis,requested->wind};
    route_exhaust_config prepared=revised;
    /* Retain at least the originally authored physical parcel lifetime
     * after deriving the slightly finer route-specific resolution. */
    const double lifetime=(double)requested->plume.lifetime_ticks*requested->plume.fixed_tick_seconds;
    const double ticks=ceil(lifetime/candidate.step_seconds);
    if(!isfinite(lifetime)||!isfinite(ticks)||ticks<1.0||ticks>(double)(UINT64_C(1)<<52U))return false;
    prepared.plume.lifetime_ticks=(uint64_t)ticks;
    prepared.plume.fixed_tick_seconds=candidate.step_seconds;
    size_t capacity=0,bytes=0;
    if(!plume_stream_required_capacity(&prepared.plume,&capacity,&bytes))return false;
    *actual=prepared;
    *clock=candidate;
    return true;
}

bool route_exhaust_initialize_timed(const route_exhaust_config* config,const route_clock* clock,
    const sandbox3d_route_visual_rig* rig,vehicle_exhaust_state state,plume_particle* storage,size_t count,
    route_exhaust_runtime* out)
{
    double endpoint=0.0;
    if(!clock||!config||!out||config->plume.fixed_tick_seconds!=clock->step_seconds||
        !route_clock_sample(clock,clock->total_ticks,&endpoint)||endpoint!=clock->duration_seconds)return false;
    if(!route_exhaust_initialize(config,rig,state,storage,count,out))return false;
    out->clock=*clock;
    return true;
}

bool route_exhaust_advance_to(route_exhaust_runtime* runtime,double elapsed,route_exhaust_tick_input_fn input,
    void* context,vehicle_exhaust_output* out,sandbox3d_route_point_motion* motion,uint64_t* performed)
{
    if(!runtime||!runtime->clock.total_ticks||!input||!out||!motion||!performed||
        elapsed<runtime->last_admitted_seconds)return false;
    uint64_t target=0;
    if(!route_clock_target(&runtime->clock,elapsed,&target)||target<runtime->completed_ticks)return false;
    *performed=0U;
    while(runtime->completed_ticks<target)
    {
        const uint64_t next=runtime->completed_ticks+1U;
        double time=0.0;
        route_exhaust_tick_request request={0};
        if(!route_clock_sample(&runtime->clock,next,&time)||!input(context,runtime,next,time,&request)||
            !route_exhaust_tick(runtime,request.ignition,request.gear_ratio,request.road_grade_radians,out,motion))
            return false;
        ++*performed;
    }
    runtime->last_admitted_seconds=elapsed;
    return true;
}

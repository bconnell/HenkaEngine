#include "project_exhaust_player.h"
#include <henka/assets.h>
#include <henka/memory.h>
#include <math.h>
#include <stdio.h>

static bool same_vehicle(const route_exhaust_profile* a,const route_exhaust_profile* b)
{
    return a&&b&&a->thermal.identity.entity_id==b->thermal.identity.entity_id&&
        a->thermal.identity.behavior_id==b->thermal.identity.behavior_id&&a->thermal.key==b->thermal.key;
}
henka_result sandbox3d_project_exhaust_initialize(sandbox3d_project_exhaust_player* p,henka_engine* engine,
    const sandbox3d_project_routes* routes,henka_script_state_store* store,bool check)
{
    if(!p||!engine||p->catalog)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!routes||!routes->exhaust_vehicle_count)return HENKA_SUCCESS;
    henka_result result=sandbox3d_project_routes_validate_exhaust_state(routes,store);
    if(result!=HENKA_SUCCESS)return result;
    sandbox3d_project_exhaust_player candidate={0};candidate.catalog=routes;
    const henka_shader_contract_desc contract={HENKA_SHADER_CONTRACT_MATERIAL,2U};
    result=henka_assets_load_shader_with_contract(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&contract,&candidate.shader);
    if(result==HENKA_SUCCESS)
    {
        henka_material material=henka_material_particle_scatter_default();
        material.shader=candidate.shader;result=henka_material_validate(&material);
    }
    if(result==HENKA_SUCCESS&&!check)
    {
        const size_t count=routes->exhaust_vehicle_count;
        if(count>SIZE_MAX/sizeof(*candidate.parked_leases)||count>SIZE_MAX/sizeof(*candidate.parked_next))
            result=HENKA_ERROR_LIMIT;
        else
        {
            candidate.parked_leases=henka_calloc(count,sizeof(*candidate.parked_leases));
            candidate.parked_next=henka_calloc(count,sizeof(*candidate.parked_next));
            if(!candidate.parked_leases||!candidate.parked_next)result=HENKA_ERROR_OUT_OF_MEMORY;
        }
        /* Prepare missing records on an independent store, so even several
         * vehicles cannot partially migrate the live project. */
        henka_script_state_store* staged=NULL;
        if(result==HENKA_SUCCESS)result=henka_script_state_store_clone(store,&staged);
        for(size_t i=0;result==HENKA_SUCCESS&&i<count;++i)
            result=thermal_prepare(&routes->exhaust_vehicles[i]->thermal,staged);
        if(result==HENKA_SUCCESS)result=henka_script_state_store_commit_candidate(store,staged);
        henka_script_state_store_destroy(staged);
    }
    if(result!=HENKA_SUCCESS){henka_free(candidate.parked_leases);henka_free(candidate.parked_next);return result;}
    *p=candidate;return HENKA_SUCCESS;
}
void sandbox3d_project_exhaust_pause(sandbox3d_project_exhaust_player* p)
{
    if(p){p->parked_sample=0;p->parked_anchored=false;}
}
henka_result sandbox3d_project_exhaust_parked_now(sandbox3d_project_exhaust_player* p,henka_script_state_store* store)
{
    if(!p)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!p->catalog)return HENKA_SUCCESS;
    if(!store||!p->parked_leases||!p->parked_next)return HENKA_ERROR_INVALID_STATE;
    uint64_t now=0;henka_result result=henka_time_monotonic_now_ns(&now);
    if(result!=HENKA_SUCCESS)return result;
    if(!p->parked_anchored){p->parked_sample=now;p->parked_anchored=true;return HENKA_SUCCESS;}
    if(now<p->parked_sample)return HENKA_ERROR_INVALID_STATE;
    const double seconds=(double)(now-p->parked_sample)/1e9;
    if(seconds==0)return HENKA_SUCCESS;
    const vehicle_exhaust_input off={false,0,0,0,1,0,seconds};
    const size_t count=p->catalog->exhaust_vehicle_count;
    /* Read and validate every parked vehicle before committing any.
     * All records were reserved at startup; publication allocates nothing. */
    for(size_t i=0;i<count;++i)
    {
        const route_exhaust_profile* profile=p->catalog->exhaust_vehicles[i];
        p->parked_leases[i]=(thermal_lease){0};
        if(same_vehicle(profile,p->active))continue;
        result=thermal_checkout(&profile->thermal,store,&p->parked_leases[i]);
        if(result!=HENKA_SUCCESS)return result;
        p->parked_next[i]=p->parked_leases[i].original;
        vehicle_exhaust_output output={0};
        if(!vehicle_exhaust_step(&profile->config.vehicle,&profile->parked_air,&off,&p->parked_next[i],&output)||
            output.source.dry_mass_kg_s!=0)return HENKA_ERROR_INVALID_STATE;
    }
    for(size_t i=0;i<count;++i)
        if(p->parked_leases[i].active)
        {
            result=thermal_commit(&p->parked_leases[i],store,p->parked_next[i]);
            if(result!=HENKA_SUCCESS)return result;
        }
    p->parked_sample=now;return HENKA_SUCCESS;
}
henka_result sandbox3d_project_exhaust_begin(sandbox3d_project_exhaust_player* p,henka_engine* engine,henka_scene* scene,
    const route_exhaust_profile* profile,const sandbox3d_route_visual_rig* rig,henka_script_state_store* store,double duration)
{
    if(!profile)return HENKA_SUCCESS;
    if(!p||!p->catalog||!p->shader||p->active||p->render||p->particles||!scene||!rig||
        !store||duration!=profile->clock.duration_seconds)return HENKA_ERROR_INVALID_STATE;
    thermal_lease lease={0};
    henka_result result=thermal_checkout(&profile->thermal,store,&lease);
    size_t capacity=0,bytes=0;
    if(result==HENKA_SUCCESS&&!plume_stream_required_capacity(&profile->config.plume,&capacity,&bytes))
        result=HENKA_ERROR_INVALID_ARGUMENT;
    if(result==HENKA_SUCCESS)
    {
        p->particles=henka_calloc(1U,bytes);
        if(!p->particles)result=HENKA_ERROR_OUT_OF_MEMORY;
    }
    if(result==HENKA_SUCCESS)
        result=plume_render_create(engine,scene,p->shader,&profile->optics,capacity,&p->render);
    if(result==HENKA_SUCCESS&&!route_exhaust_initialize_timed(&profile->config,&profile->clock,rig,
        lease.original,p->particles,capacity*2U,&p->runtime))
        result=HENKA_ERROR_INVALID_STATE;
    if(result!=HENKA_SUCCESS)
    {
        const henka_result retired=plume_render_destroy(&p->render);
        henka_free(p->particles);p->particles=NULL;
        return retired==HENKA_SUCCESS?result:retired;
    }
    p->thermal=lease;p->active=profile;p->final_reported=false;
    return HENKA_SUCCESS;
}
static bool operating_input(void* context,const route_exhaust_runtime* runtime,uint64_t tick,double seconds,
    route_exhaust_tick_request* request)
{
    const route_exhaust_profile* p=context;
    (void)runtime;(void)seconds;
    double grade=0,gear=0;
    if(!p||!request||!route_track_sample(&p->track,tick,&grade,&gear))return false;
    *request=(route_exhaust_tick_request){p->ignition_on_travel,gear,grade};return true;
}
henka_result sandbox3d_project_exhaust_advance(sandbox3d_project_exhaust_player* p,double elapsed,
    const henka_camera* camera,bool diagnostic)
{
    if(!p)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!p->active)return HENKA_SUCCESS;
    vehicle_exhaust_output output={0};sandbox3d_route_point_motion motion={0};uint64_t ticks=0;
    if(!route_exhaust_advance_to(&p->runtime,elapsed,operating_input,(void*)p->active,&output,&motion,&ticks))
        return HENKA_ERROR_INVALID_STATE;
    henka_result result=plume_render_publish(p->render,&p->runtime.plume,camera);
    if(result==HENKA_SUCCESS&&diagnostic&&!p->final_reported&&p->runtime.completed_ticks==p->runtime.clock.total_ticks)
    {
        printf("HENKA_AUTOMATION_DIAGNOSTIC project_exhaust_final ticks=%llu duration=%.17g wall_c=%.17g parcels=%zu unmet_ticks=%llu max_unmet_n=%.9g.\n",
            (unsigned long long)p->runtime.completed_ticks,p->runtime.clock.duration_seconds,p->runtime.thermal.wall_c,
            p->runtime.plume.count,(unsigned long long)p->runtime.unmet_wheel_ticks,p->runtime.max_unmet_wheel_force_n);
        fflush(stdout);p->final_reported=true;
    }
    return result;
}
henka_result sandbox3d_project_exhaust_release(sandbox3d_project_exhaust_player* p,henka_script_state_store* store)
{
    if(!p)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=HENKA_SUCCESS;
    if(p->active)result=thermal_commit(&p->thermal,store,p->runtime.thermal);
    const henka_result retired=plume_render_destroy(&p->render);
    if(result==HENKA_SUCCESS)result=retired;
    henka_free(p->particles);p->particles=NULL;
    p->active=NULL;p->thermal=(thermal_lease){0};p->runtime=(route_exhaust_runtime){0};
    sandbox3d_project_exhaust_pause(p);return result;
}
void sandbox3d_project_exhaust_destroy_retired(sandbox3d_project_exhaust_player* p)
{
    if(!p)return;
    plume_render_destroy_after_scene_retired(&p->render);
    henka_free(p->particles);henka_free(p->parked_leases);henka_free(p->parked_next);
    *p=(sandbox3d_project_exhaust_player){0};
}

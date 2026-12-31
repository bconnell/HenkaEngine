#include "thermal_checkpoint.h"
#include <math.h>
#include <string.h>

static bool valid_wall(double v){return isfinite(v)&&v>=-50&&v<=700;}
static bool valid_binding(const thermal_binding* b)
{
    return b&&b->identity.entity_id&&b->identity.behavior_id&&b->key&&valid_wall(b->initial_wall_c);
}
static bool same_binding_key(const thermal_binding* a,const thermal_binding* b)
{
    return a->identity.entity_id==b->identity.entity_id&&a->identity.behavior_id==b->identity.behavior_id&&a->key==b->key;
}
static henka_result read(const thermal_binding* b,const henka_script_state_store* store,double* v,bool* present)
{
    if(!valid_binding(b)||!store||!v||!present)return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_script_state_store_get_host_float64(store,b->identity,b->key,v,present);
    if(result!=HENKA_SUCCESS)return result;
    return *present&&!valid_wall(*v)?HENKA_ERROR_INVALID_STATE:HENKA_SUCCESS;
}
henka_result thermal_validate_catalog(const thermal_binding* bindings,size_t count,const henka_script_state_store* store)
{
    if(!store||(count&&!bindings))return HENKA_ERROR_INVALID_ARGUMENT;
    size_t matched=0;
    for(size_t i=0;i<count;++i)
    {
        for(size_t j=0;j<i;++j)if(same_binding_key(&bindings[i],&bindings[j]))return HENKA_ERROR_INVALID_ARGUMENT;
        double value=0;bool present=false;
        const henka_result result=read(&bindings[i],store,&value,&present);
        if(result!=HENKA_SUCCESS)return result;
        if(present)++matched;
    }
    return matched==henka_script_state_store_get_host_float64_count(store)?HENKA_SUCCESS:HENKA_ERROR_INVALID_STATE;
}
henka_result thermal_prepare(const thermal_binding* b,henka_script_state_store* store)
{
    double value=0;bool present=false;
    const henka_result result=read(b,store,&value,&present);
    return result==HENKA_SUCCESS&&!present?
        henka_script_state_store_set_host_float64(store,b->identity,b->key,b->initial_wall_c):result;
}
henka_result thermal_checkout(const thermal_binding* b,const henka_script_state_store* store,thermal_lease* out)
{
    if(!out||out->active)return HENKA_ERROR_INVALID_ARGUMENT;
    double value=0;bool present=false;
    const henka_result result=read(b,store,&value,&present);
    if(result!=HENKA_SUCCESS)return result;
    if(!present)return HENKA_ERROR_INVALID_STATE;
    *out=(thermal_lease){*b,{value},true};return HENKA_SUCCESS;
}
henka_result thermal_commit(thermal_lease* lease,henka_script_state_store* store,vehicle_exhaust_state next)
{
    if(!lease||!lease->active||!valid_wall(next.wall_c))return HENKA_ERROR_INVALID_ARGUMENT;
    double value=0;bool present=false;
    henka_result result=read(&lease->binding,store,&value,&present);
    if(result!=HENKA_SUCCESS)return result;
    if(!present||memcmp(&value,&lease->original.wall_c,sizeof value))return HENKA_ERROR_INVALID_STATE;
    result=henka_script_state_store_set_host_float64(store,lease->binding.identity,lease->binding.key,next.wall_c);
    if(result==HENKA_SUCCESS)lease->original=next;
    return result;
}
henka_result thermal_cool(thermal_lease* lease,henka_script_state_store* store,const vehicle_exhaust_desc* vehicle,
    const moist_plume_atmosphere* air,double seconds)
{
    if(!lease||!lease->active||!isfinite(seconds)||seconds<0)return HENKA_ERROR_INVALID_ARGUMENT;
    if(seconds==0)return thermal_commit(lease,store,lease->original);
    vehicle_exhaust_state next=lease->original;
    const vehicle_exhaust_input off={false,0,0,0,1,0,seconds};
    vehicle_exhaust_output output={0};
    if(!vehicle_exhaust_step(vehicle,air,&off,&next,&output)||output.source.dry_mass_kg_s!=0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    return thermal_commit(lease,store,next);
}

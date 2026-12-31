#include "route_exhaust_profile.h"
#include <henka/persistence.h>
#include <henka/memory.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool integer(const char** input,char separator,uint64_t* out)
{
    if(!input||!*input||!out)return false;
    const char* p=*input;
    if(*p<'0'||*p>'9'||(*p=='0'&&p[1]>='0'&&p[1]<='9'))return false;
    uint64_t v=0;
    while(*p>='0'&&*p<='9')
    {
        const uint64_t digit=(uint64_t)(*p-'0');
        if(v>(UINT64_MAX-digit)/10U)return false;
        v=v*10U+digit;++p;
    }
    if(*p!=separator)return false;
    *out=v;*input=p+(separator?1:0);return true;
}
static bool u64_value(const henka_settings* s,const char* key,uint64_t* out)
{
    const char* raw=henka_settings_get_string(s,key,NULL);
    return raw&&integer(&raw,'\0',out);
}
static bool tuple(const henka_settings* s,const char* key,double* out,size_t n)
{
    const char* raw=henka_settings_get_string(s,key,NULL);
    return raw&&sandbox3d_route_parse_decimal_list(raw,out,n)==HENKA_SUCCESS;
}
static bool narrow(double d,float* out)
{
    if(!isfinite(d)||fabs(d)>FLT_MAX)return false;
    const float f=(float)d;
    if(!isfinite(f)||(f==0&&d!=0))return false;
    *out=f;return true;
}
static bool hvec(const henka_settings* s,const char* key,henka_vec3* out)
{
    double a[3]={0};return tuple(s,key,a,3)&&narrow(a[0],&out->x)&&narrow(a[1],&out->y)&&narrow(a[2],&out->z);
}
static bool track_keys(const henka_settings* s,const char* prefix,route_track_key* out,size_t count)
{
    for(size_t i=0;i<count;++i)
    {
        char key[64];
        const int n=snprintf(key,sizeof key,"%s.%zu",prefix,i);
        if(n<0||(size_t)n>=sizeof key)return false;
        const char* raw=henka_settings_get_string(s,key,NULL);
        uint64_t tick=0;double value=0;
        if(!raw||!integer(&raw,',',&tick)||sandbox3d_route_parse_decimal_list(raw,&value,1)!=HENKA_SUCCESS)
            return false;
        out[i]=(route_track_key){tick,value};
    }
    return true;
}
void route_exhaust_profile_destroy(route_exhaust_profile* p)
{
    if(!p)return;
    henka_free(p->grades);henka_free(p->gears);henka_free(p);
}
static bool parse_optics(const henka_settings* s,plume_render_desc* o)
{
    uint64_t resolution=0;double x[6]={0};float albedo=0;
    if(!u64_value(s,"kernel_resolution",&resolution)||resolution==0||
        resolution>INT_MAX||resolution>SIZE_MAX/resolution/4U||
        !tuple(s,"optics",x,6)||!narrow(x[5],&albedo))return false;
    if(x[0]<=0||x[1]<=0||x[2]<=0||x[3]<=0||x[4]<0||albedo<0||albedo>1)return false;
    *o=(plume_render_desc){(size_t)resolution,x[0],x[1],x[2],x[3],x[4],albedo};
    return true;
}
static henka_result decode(const henka_settings* s,double expected,route_exhaust_profile* p)
{
    const size_t fixed_keys=21U;
    const size_t total=henka_settings_get_entry_count(s);
    uint64_t version=0,declared_ticks=0,ng=0,nr=0,emission=0,life=0;
    double duration=0,step=0,initial=0;
    if(!u64_value(s,"version",&version)||version!=1U||!tuple(s,"duration",&duration,1)||
        duration!=expected||!u64_value(s,"tick_count",&declared_ticks)||!tuple(s,"max_step",&step,1)||
        !tuple(s,"initial_wall_c",&initial,1)||!u64_value(s,"grade_count",&ng)||
        !u64_value(s,"gear_count",&nr)||!u64_value(s,"emission_ticks",&emission)||
        !u64_value(s,"lifetime_ticks",&life)||!parse_optics(s,&p->optics)||
        !ng||!nr||ng>SIZE_MAX/sizeof(route_track_key)||nr>SIZE_MAX/sizeof(route_track_key)||
        total<fixed_keys||ng>total-fixed_keys||nr!=total-fixed_keys-(size_t)ng)
        return HENKA_ERROR_ASSET_SOURCE;
    const char* ids=henka_settings_get_string(s,"state",NULL);uint64_t entity=0,behavior=0,key=0;
    if(!ids||!integer(&ids,',',&entity)||!integer(&ids,',',&behavior)||!integer(&ids,'\0',&key)||
        !entity||!behavior||!key||key>UINT32_MAX||initial< -50||initial>700)
        return HENKA_ERROR_ASSET_SOURCE;
    p->thermal=(thermal_binding){{entity,behavior},(uint32_t)key,initial};
    route_exhaust_config requested={0};
    double v[19]={0},air[3]={0},parked[3]={0},wind[3]={0},plume[3]={0};
    if(!tuple(s,"vehicle",v,19)||!tuple(s,"air",air,3)||!tuple(s,"parked_air",parked,3)||!tuple(s,"wind",wind,3)||
        !tuple(s,"plume",plume,3)||!hvec(s,"outlet",&requested.local_outlet)||
        !hvec(s,"axis",&requested.local_axis)||!emission||!life)
        return HENKA_ERROR_ASSET_SOURCE;
    requested.vehicle=(vehicle_exhaust_desc){v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8],
        v[9],v[10],v[11],v[12],v[13],v[14],v[15],v[16],v[17],v[18],
        /* outlet area is a separate explicit field */
        0};
    if(!tuple(s,"outlet_area",&requested.vehicle.outlet_area_m2,1))return HENKA_ERROR_ASSET_SOURCE;
    requested.atmosphere=(moist_plume_atmosphere){air[0],air[1],air[2]};
    p->parked_air=(moist_plume_atmosphere){parked[0],parked[1],parked[2]};
    const char* ignition=henka_settings_get_string(s,"ignition",NULL);
    if(!ignition||(strcmp(ignition,"on")&&strcmp(ignition,"off")))return HENKA_ERROR_ASSET_SOURCE;
    p->ignition_on_travel=!strcmp(ignition,"on");
    requested.wind=(plume_vec3){wind[0],wind[1],wind[2]};
    requested.plume=(plume_stream_desc){step,emission,life,plume[0],plume[1],plume[2]};
    const double axis_length=hypot(hypot(requested.local_axis.x,requested.local_axis.y),requested.local_axis.z);
    if(!isfinite(axis_length)||fabs(axis_length-1)>1e-6||
        !route_exhaust_prepare_timed_config(&requested,expected,&p->config,&p->clock)||
        p->clock.total_ticks!=declared_ticks||ng>declared_ticks||nr>declared_ticks)
        return HENKA_ERROR_ASSET_SOURCE;
    vehicle_exhaust_state thermal={initial};vehicle_exhaust_output output={0};
    const vehicle_exhaust_input off={false,0,0,0,1,0,p->clock.step_seconds};
    if(!vehicle_exhaust_step(&p->config.vehicle,&p->config.atmosphere,&off,&thermal,&output))
        return HENKA_ERROR_ASSET_SOURCE;
    thermal.wall_c=initial;
    if(!vehicle_exhaust_step(&p->config.vehicle,&p->parked_air,&off,&thermal,&output))
        return HENKA_ERROR_ASSET_SOURCE;
    p->grades=henka_calloc((size_t)ng,sizeof(*p->grades));p->gears=henka_calloc((size_t)nr,sizeof(*p->gears));
    if(!p->grades||!p->gears)return HENKA_ERROR_OUT_OF_MEMORY;
    if(!track_keys(s,"grade",p->grades,(size_t)ng)||!track_keys(s,"gear",p->gears,(size_t)nr))
        return HENKA_ERROR_ASSET_SOURCE;
    p->track=(route_track){declared_ticks,p->grades,(size_t)ng,p->gears,(size_t)nr};
    return route_track_validate(&p->track)?HENKA_SUCCESS:HENKA_ERROR_ASSET_SOURCE;
}
henka_result route_exhaust_profile_load(const char* root,const char* filename,double expected,route_exhaust_profile** out)
{
    if(!root||!filename||!out||*out||!isfinite(expected)||expected<=0)return HENKA_ERROR_INVALID_ARGUMENT;
    char* resolved=NULL;henka_settings* settings=NULL;
    henka_result result=henka_path_resolve_confined(root,filename,&resolved);
    if(result==HENKA_SUCCESS)result=henka_settings_create(&settings);
    if(result==HENKA_SUCCESS)result=henka_settings_load_file_unique(settings,resolved);
    route_exhaust_profile* p=NULL;
    if(result==HENKA_SUCCESS)
    {
        p=henka_calloc(1,sizeof(*p));
        if(!p)result=HENKA_ERROR_OUT_OF_MEMORY;
    }
    if(result==HENKA_SUCCESS)result=decode(settings,expected,p);
    henka_settings_destroy(settings);henka_free(resolved);
    if(result!=HENKA_SUCCESS)route_exhaust_profile_destroy(p);else *out=p;
    return result;
}

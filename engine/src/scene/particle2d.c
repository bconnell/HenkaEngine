#include <henka/scene2d_runtime.h>
#include <math.h>

#define PARTICLE_PI 3.14159265358979323846
static bool range(float x,float lo,float hi) {return isfinite(x) && x>=lo && x<=hi;}
static bool vector_range(henka_vec2 v,float lo,float hi) {return range(v.x,lo,hi) && range(v.y,lo,hi);}

henka_result henka_particle2d_validate(const henka_particle2d_config* c,size_t* max_live)
{
    if (!c || !max_live || c->delay_ticks>36000U || !c->interval_ticks || c->interval_ticks>36000U ||
        !c->burst_count || c->burst_count>HENKA_PARTICLE2D_MAX_LIVE ||
        !c->lifetime_ticks || c->lifetime_ticks>3600U || c->duration_ticks>36000U ||
        !vector_range(c->velocity_min,-1000,1000) || !vector_range(c->velocity_max,-1000,1000) ||
        c->velocity_min.x>c->velocity_max.x || c->velocity_min.y>c->velocity_max.y ||
        !vector_range(c->acceleration,-1000,1000) ||
        !range(c->start_scale,0.001f,100) || !range(c->end_scale,0.001f,100) ||
        !range(c->end_alpha,0,1) || !range(c->spin_min,-100,100) || !range(c->spin_max,-100,100) ||
        c->spin_min>c->spin_max) return HENKA_ERROR_INVALID_ARGUMENT;
    uint32_t bursts=1U+(c->lifetime_ticks-1U)/c->interval_ticks;
    if (c->duration_ticks)
    {
        const uint32_t finite=1U+(c->duration_ticks-1U)/c->interval_ticks;
        if (finite<bursts) bursts=finite;
    }
    if (bursts>HENKA_PARTICLE2D_MAX_LIVE/c->burst_count) return HENKA_ERROR_LIMIT;
    *max_live=(size_t)bursts*c->burst_count;
    return HENKA_SUCCESS;
}

henka_result henka_particle2d_validate_source(const henka_particle2d_config* c,const henka_sprite2d_item* source,size_t* maximum)
{
    if (!maximum || henka_sprite2d_validate_item(source)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t n;
    henka_result r=henka_particle2d_validate(c,&n);
    if (r!=HENKA_SUCCESS) return r;
    henka_scene2d_transform origin;
    henka_sprite2d_quad quad;
    if (henka_scene2d_transform_decode(&source->world,&origin)!=HENKA_SUCCESS ||
        henka_sprite2d_build_quad(&source->region,&quad)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    const double low=fmin(c->start_scale,c->end_scale),high=fmax(c->start_scale,c->end_scale);
    if (origin.scale.x*low<0.0001 || origin.scale.y*low<0.0001 ||
        origin.scale.x*high>10000 || origin.scale.y*high>10000) return HENKA_ERROR_NUMERIC_RANGE;
    double radius=0;
    for (size_t i=0;i<4;++i)
        radius=fmax(radius,hypot((double)quad.position[i].x*origin.scale.x,(double)quad.position[i].y*origin.scale.y)*high);
    const double t=(double)(c->lifetime_ticks-1U)/HENKA_PARTICLE2D_HZ;
    const double x=fabs(origin.position.x)+fmax(fabs(c->velocity_min.x),fabs(c->velocity_max.x))*t+
        0.5*fabs(c->acceleration.x)*t*t+radius;
    const double y=fabs(origin.position.y)+fmax(fabs(c->velocity_min.y),fabs(c->velocity_max.y))*t+
        0.5*fabs(c->acceleration.y)*t*t+radius;
    /* Leave a small float rounding margin at the canonical vertex limit. */
    if (x>999999.5 || y>999999.5) return HENKA_ERROR_NUMERIC_RANGE;
    *maximum=n;return HENKA_SUCCESS;
}

static uint64_t mix(uint64_t x)
{
    x^=x>>30;x*=UINT64_C(0xbf58476d1ce4e5b9);
    x^=x>>27;x*=UINT64_C(0x94d049bb133111eb);
    return x^(x>>31);
}
static double random_unit(uint64_t seed,uint64_t birth,uint32_t index,uint32_t channel)
{
    const uint64_t x=mix(seed^mix(birth)^mix((uint64_t)index*4U+channel+UINT64_C(0x9e3779b97f4a7c15)));
    return (double)(x>>40)/16777216.0;
}
static double lerp(double a,double b,double t) {return a+(b-a)*t;}

static henka_result particle(const henka_particle2d_config* c,const henka_sprite2d_item* source,
    const henka_scene2d_transform* origin,uint64_t birth,uint32_t index,uint64_t age,henka_sprite2d_item* out)
{
    const double t=(double)age/HENKA_PARTICLE2D_HZ,progress=(double)age/c->lifetime_ticks;
    const double vx=lerp(c->velocity_min.x,c->velocity_max.x,random_unit(c->seed,birth,index,0));
    const double vy=lerp(c->velocity_min.y,c->velocity_max.y,random_unit(c->seed,birth,index,1));
    const double spin=lerp(c->spin_min,c->spin_max,random_unit(c->seed,birth,index,2));
    const double scale=lerp(c->start_scale,c->end_scale,progress);
    henka_scene2d_transform pose=*origin;
    pose.position.x=(float)(origin->position.x+vx*t+0.5*c->acceleration.x*t*t);
    pose.position.y=(float)(origin->position.y+vy*t+0.5*c->acceleration.y*t*t);
    pose.scale.x=(float)(origin->scale.x*scale);pose.scale.y=(float)(origin->scale.y*scale);
    pose.rotation_radians=(float)remainder(origin->rotation_radians+spin*t,2.0*PARTICLE_PI);
    henka_sprite2d_item next=*source;
    if (c->additive) next.material_key=HENKA_SPRITE2D_MATERIAL_ADDITIVE;
    next.tint.w=(float)(source->tint.w*lerp(1,c->end_alpha,progress));
    henka_result r=henka_scene2d_transform_encode(&pose,&next.world);
    if (r==HENKA_SUCCESS) r=henka_sprite2d_validate_item(&next);
    if (r!=HENKA_SUCCESS) return r;
    *out=next;return HENKA_SUCCESS;
}

static henka_result particle_sample(const henka_particle2d_config* c,const henka_sprite2d_item* source,
    uint64_t tick,const henka_particle2d_birth_origin* history,size_t history_capacity,
    henka_sprite2d_item* items,size_t capacity,size_t* required)
{
    size_t maximum;
    if (!required || (!items && capacity) || capacity>HENKA_PARTICLE2D_MAX_LIVE ||
        (!history && history_capacity) || history_capacity>HENKA_PARTICLE2D_MAX_LIVE ||
        henka_sprite2d_validate_item(source)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_particle2d_validate_source(c,source,&maximum);
    if (r!=HENKA_SUCCESS) return r;
    if (history && history_capacity<maximum/c->burst_count) return HENKA_ERROR_LIMIT;
    if (!source->visible || source->tint.w==0 || tick<=c->delay_ticks)
    {*required=0;return HENKA_SUCCESS;}
    const uint64_t elapsed=tick-(uint64_t)c->delay_ticks-1U;
    const uint64_t first_age=elapsed>=c->lifetime_ticks?elapsed-c->lifetime_ticks+1U:0U;
    const uint64_t first=first_age/c->interval_ticks+(first_age%c->interval_ticks!=0U?1U:0U);
    uint64_t last=elapsed/c->interval_ticks;
    if (c->duration_ticks)
    {
        const uint64_t final=(c->duration_ticks-1U)/c->interval_ticks;
        if (last>final) last=final;
    }
    if (first>last) {*required=0;return HENKA_SUCCESS;}
    const uint64_t groups=last-first+1U;
    if (groups>maximum/c->burst_count) return HENKA_ERROR_INVALID_STATE;
    const size_t n=(size_t)groups*c->burst_count;
    if (items && capacity<n) {*required=n;return HENKA_ERROR_LIMIT;}
    henka_scene2d_transform origin;
    r=henka_scene2d_transform_decode(&source->world,&origin);
    if (r!=HENKA_SUCCESS) return r;
    for (unsigned pass=0;pass<(items?2U:1U);++pass)
    {
        size_t at=0;
        for (uint64_t k=0;k<groups;++k)
        {
            const uint64_t group=first+k,birth=group*c->interval_ticks;
            henka_scene2d_transform birth_pose=origin;
            if (history)
            {
                const henka_particle2d_birth_origin* entry=&history[group%history_capacity];
                if (!entry->valid || entry->group!=group) return HENKA_ERROR_INVALID_STATE;
                birth_pose.position=entry->position;
            }
            for (uint32_t j=0;j<c->burst_count;++j)
            {
                henka_sprite2d_item next;
                r=particle(c,source,&birth_pose,birth,j,elapsed-birth,&next);
                if (r!=HENKA_SUCCESS) return r;
                if (pass) items[at]=next;
                ++at;
            }
        }
    }
    *required=n;return HENKA_SUCCESS;
}


henka_result henka_particle2d_sample(const henka_particle2d_config* c,const henka_sprite2d_item* source,
    uint64_t tick,henka_sprite2d_item* items,size_t capacity,size_t* required)
{
    return particle_sample(c,source,tick,NULL,0,items,capacity,required);
}

henka_result henka_particle2d_sample_history(const henka_particle2d_config* c,const henka_sprite2d_item* source,
    uint64_t tick,const henka_particle2d_birth_origin* history,size_t history_capacity,
    henka_sprite2d_item* items,size_t capacity,size_t* required)
{
    if (!history || !history_capacity) return HENKA_ERROR_INVALID_ARGUMENT;
    return particle_sample(c,source,tick,history,history_capacity,items,capacity,required);
}

#include "plume_render.h"
#include <henka/mesh.h>
#include <henka/texture.h>
#include <henka/model.h>
#include <henka/memory.h>
#include <math.h>
#include <float.h>
#include <limits.h>
#include <string.h>

typedef struct depth_item {double depth;size_t ordinal;} depth_item;
struct plume_render {
    henka_scene* scene;
    henka_entity entity;
    henka_mesh_stream* stream;
    henka_texture* texture;
    henka_model_vertex* vertices;
    uint32_t* indices;
    depth_item* order;
    size_t capacity;
    double kernel_mean,extinction_per_kg;
    plume_render_desc desc;
    bool faulted;
};

static bool positive(double v){return isfinite(v)&&v>0;}
static bool valid_desc(const plume_render_desc* d)
{
    return d&&d->kernel_resolution&&d->kernel_resolution<=INT_MAX &&
        d->kernel_resolution<=SIZE_MAX/d->kernel_resolution/4U &&
        positive(d->droplet_radius_m)&&positive(d->extinction_efficiency)&&
        positive(d->liquid_density_kg_m3)&&positive(d->parcel_radius_scale)&&
        isfinite(d->eddy_diffusivity_m2_s)&&d->eddy_diffusivity_m2_s>=0 &&
        isfinite(d->scattering_albedo)&&d->scattering_albedo>=0&&d->scattering_albedo<=1;
}
static void free_resources(plume_render* p)
{
    if(!p)return;
    henka_mesh_stream_destroy(p->stream);
    henka_texture_destroy(p->texture);
    henka_free(p->vertices);henka_free(p->indices);henka_free(p->order);henka_free(p);
}
static henka_result build_kernel(henka_engine* engine,plume_render* p)
{
    const size_t n=p->desc.kernel_resolution;
    unsigned char* pixels=henka_malloc(n*n*4U);
    if(!pixels)return HENKA_ERROR_OUT_OF_MEMORY;
    double sum=0;
    for(size_t y=0;y<n;++y)for(size_t x=0;x<n;++x)
    {
        const double u=2*((double)x+.5)/(double)n-1,v=2*((double)y+.5)/(double)n-1;
        const double r=hypot(u,v),edge=fmax(0,1-r*r),variation=.85+.15*sin(7*u+3*v)*cos(6*v-2*u);
        const double opacity=r<1?fmax(0,fmin(1,exp(-2.4*r*r)*edge*variation)):0;
        const size_t i=(y*n+x)*4U;
        pixels[i]=pixels[i+1U]=pixels[i+2U]=255;pixels[i+3U]=(unsigned char)round(255*opacity);
        sum+=(double)pixels[i+3U]/255.;
    }
    p->kernel_mean=sum/((double)n*(double)n);
    henka_texture_descriptor desc=henka_texture_descriptor_default_color();
    desc.wrap_u=desc.wrap_v=HENKA_TEXTURE_WRAP_CLAMP_TO_EDGE;
    const henka_result result=positive(p->kernel_mean)?henka_texture_create_from_rgba8_with_descriptor(
        engine,(int)n,(int)n,pixels,&desc,&p->texture):HENKA_ERROR_INVALID_ARGUMENT;
    henka_free(pixels);return result;
}

henka_result plume_render_create(henka_engine* engine,henka_scene* scene,henka_shader* shader,
    const plume_render_desc* desc,size_t capacity,plume_render** out)
{
    if(!engine||!scene||!shader||!out||*out||!valid_desc(desc)||!capacity ||
        capacity>(size_t)INT_MAX/6U || capacity>SIZE_MAX/4U/sizeof(henka_model_vertex) ||
        capacity>SIZE_MAX/6U/sizeof(uint32_t) || capacity>SIZE_MAX/sizeof(depth_item))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(!henka_scene_has_render_revision_capacity(scene,3U))return HENKA_ERROR_LIMIT;
    plume_render* p=henka_calloc(1,sizeof(*p));
    if(!p)return HENKA_ERROR_OUT_OF_MEMORY;
    p->scene=scene;p->desc=*desc;p->capacity=capacity;
    p->extinction_per_kg=3*desc->extinction_efficiency/(4*desc->liquid_density_kg_m3*desc->droplet_radius_m);
    henka_result result=positive(p->extinction_per_kg)?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
    if(result==HENKA_SUCCESS)result=build_kernel(engine,p);
    if(result==HENKA_SUCCESS)
    {
        p->vertices=henka_calloc(capacity*4U,sizeof(*p->vertices));
        p->indices=henka_calloc(capacity*6U,sizeof(*p->indices));
        p->order=henka_calloc(capacity,sizeof(*p->order));
        if(!p->vertices||!p->indices||!p->order)result=HENKA_ERROR_OUT_OF_MEMORY;
    }
    if(result==HENKA_SUCCESS)result=henka_mesh_stream_create(engine,capacity*4U,capacity*6U,&p->stream);
    henka_material material=henka_material_particle_scatter_default();
    material.shader=shader;material.use_texture=true;material.base_color_texture=p->texture;
    if(result==HENKA_SUCCESS)result=henka_material_validate(&material);
    if(result==HENKA_SUCCESS)
    {
        p->entity=henka_scene_create_entity_named(scene,"World-space scattering particles");
        if(!p->entity)result=HENKA_ERROR_OUT_OF_MEMORY;
    }
    if(result==HENKA_SUCCESS)result=henka_scene_set_entity_material(scene,p->entity,material);
    if(result!=HENKA_SUCCESS)
    {
        if(p->entity)henka_scene_destroy_entity(scene,p->entity);
        free_resources(p);return result;
    }
    *out=p;return HENKA_SUCCESS;
}

/* Heap ordering by depth then stable source ordinal. No per-frame
 * allocator or O(n^2) insertion sort as physical parcel count grows. */
static bool less(depth_item a,depth_item b)
{
    return a.depth<b.depth||(a.depth==b.depth&&a.ordinal>b.ordinal);
}
static void sift(depth_item* items,size_t root,size_t count)
{
    while(root<count/2U)
    {
        size_t child=root*2U+1U;
        if(child+1U<count&&less(items[child],items[child+1U]))++child;
        if(!less(items[root],items[child]))break;
        depth_item tmp=items[root];items[root]=items[child];items[child]=tmp;root=child;
    }
}
static void order_far_first(depth_item* items,size_t n)
{
    for(size_t i=n/2U;i>0;--i)sift(items,i-1U,n);
    for(size_t i=n;i>1U;--i)
    {
        const depth_item t=items[0];items[0]=items[i-1U];items[i-1U]=t;sift(items,0,i-1U);
    }
    for(size_t i=0;i<n/2U;++i)
    {
        const depth_item t=items[i];items[i]=items[n-1U-i];items[n-1U-i]=t;
    }
}
static bool xyz_finite(plume_vec3 v){return isfinite(v.x)&&isfinite(v.y)&&isfinite(v.z);}
static bool f32(double d){return isfinite(d)&&fabs(d)<=FLT_MAX;}
static henka_result prepare_vertices(plume_render* p,const plume_stream* s,const henka_camera* camera,size_t* count,henka_bounds* bounds)
{
    if(!s||!camera||!count||!bounds||!henka_camera_is_valid(camera)||s->count>s->capacity||s->count>p->capacity||
        (s->count&&!s->particles)||!positive(s->desc.fixed_tick_seconds))return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_vec3 forward=henka_vec3_normalize(henka_camera_get_forward(camera));
    const henka_vec3 right=henka_vec3_normalize(henka_camera_get_right(camera));
    const henka_vec3 normal=henka_vec3_scale(forward,-1);
    const henka_vec3 up=henka_vec3_normalize(henka_vec3_cross(normal,right));
    size_t n=0;
    for(size_t i=0;i<s->count;++i)
    {
        const plume_particle* a=&s->particles[i];
        if(!xyz_finite(a->position)||!isfinite(a->liquid_mass_kg)||a->liquid_mass_kg<0||
            !isfinite(a->radius_m)||a->radius_m<0)return HENKA_ERROR_NUMERIC_RANGE;
        if(a->liquid_mass_kg==0)continue;
        if(a->radius_m<=0)return HENKA_ERROR_NUMERIC_RANGE;
        const double depth=(a->position.x-camera->position.x)*forward.x+
            (a->position.y-camera->position.y)*forward.y+(a->position.z-camera->position.z)*forward.z;
        if(!isfinite(depth))return HENKA_ERROR_NUMERIC_RANGE;
        p->order[n++]=(depth_item){depth,i};
    }
    order_far_first(p->order,n);
    double lo[3]={HUGE_VAL,HUGE_VAL,HUGE_VAL},hi[3]={-HUGE_VAL,-HUGE_VAL,-HUGE_VAL};
    for(size_t i=0;i<n;++i)
    {
        const plume_particle* a=&s->particles[p->order[i].ordinal];
        const double age=(double)a->age_ticks*s->desc.fixed_tick_seconds;
        const double base=p->desc.parcel_radius_scale*a->radius_m;
        const double radius=sqrt(base*base+2*p->desc.eddy_diffusivity_m2_s*age);
        const double area=4*radius*radius*p->kernel_mean;
        const double optical_mass=p->extinction_per_kg*a->liquid_mass_kg;
        if(!positive(radius)||!f32(radius)||!positive(area)||!isfinite(optical_mass))
            return HENKA_ERROR_NUMERIC_RANGE;
        const double tau=optical_mass/area;
        const double opacity=-expm1(-tau);
        if(!isfinite(tau)||!isfinite(opacity)||opacity<0||opacity>1)
            return HENKA_ERROR_NUMERIC_RANGE;
        for(size_t j=0;j<4U;++j)
        {
            const double sx=j==0||j==3?-1.0:1.0,sy=j<2?-1.0:1.0;
            const double x=a->position.x+radius*(sx*right.x+sy*up.x);
            const double y=a->position.y+radius*(sx*right.y+sy*up.y);
            const double z=a->position.z+radius*(sx*right.z+sy*up.z);
            if(!f32(x)||!f32(y)||!f32(z))return HENKA_ERROR_NUMERIC_RANGE;
            henka_model_vertex* v=&p->vertices[i*4U+j];memset(v,0,sizeof(*v));
            v->position=(henka_vec3){(float)x,(float)y,(float)z};
            v->normal=normal;v->tangent=(henka_vec4){right.x,right.y,right.z,1};v->tangent_valid=true;
            v->uv=(henka_vec2){(float)((sx+1)*.5),(float)((sy+1)*.5)};
            const float albedo=p->desc.scattering_albedo;
            v->color=(henka_vec4){albedo,albedo,albedo,(float)opacity};
            const double values[]={v->position.x,v->position.y,v->position.z};
            for(size_t k=0;k<3;++k){lo[k]=fmin(lo[k],values[k]);hi[k]=fmax(hi[k],values[k]);}
        }
        const uint32_t k=(uint32_t)(i*4U),indices[]={k,k+1U,k+2U,k,k+2U,k+3U};
        memcpy(&p->indices[i*6U],indices,sizeof(indices));
    }
    if(n)
    {
        float center[3],extent[3];
        for(size_t i=0;i<3;++i)
        {
            center[i]=(float)((lo[i]+hi[i])*.5);
            const double e=fmax(hi[i]-center[i],center[i]-lo[i]);
            if(!f32(center[i])||!f32(e))return HENKA_ERROR_NUMERIC_RANGE;
            extent[i]=(float)e;
            if((double)extent[i]<e)extent[i]=nextafterf(extent[i],INFINITY);
            if(!f32(extent[i]))return HENKA_ERROR_NUMERIC_RANGE;
        }
        *bounds=(henka_bounds){{center[0],center[1],center[2]},{extent[0],extent[1],extent[2]}};
    }
    *count=n;return HENKA_SUCCESS;
}

henka_result plume_render_publish(plume_render* p,const plume_stream* s,const henka_camera* camera)
{
    if(!p||p->faulted)return HENKA_ERROR_INVALID_STATE;
    henka_mesh* previous=NULL;
    henka_transform transform={0};
    if(henka_scene_get_entity_mesh(p->scene,p->entity,&previous)!=HENKA_SUCCESS ||
        previous!=henka_mesh_stream_get_mesh(p->stream) ||
        henka_scene_get_entity_transform(p->scene,p->entity,&transform)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_STATE;
    const henka_transform identity=henka_transform_identity();
    if(transform.position.x!=identity.position.x||transform.position.y!=identity.position.y||
        transform.position.z!=identity.position.z||transform.rotation.x!=identity.rotation.x||
        transform.rotation.y!=identity.rotation.y||transform.rotation.z!=identity.rotation.z||
        transform.rotation.w!=identity.rotation.w||transform.scale.x!=identity.scale.x||
        transform.scale.y!=identity.scale.y||transform.scale.z!=identity.scale.z)
        return HENKA_ERROR_INVALID_STATE;
    size_t n=0;henka_bounds bounds={0};
    henka_result result=prepare_vertices(p,s,camera,&n,&bounds);
    if(result!=HENKA_SUCCESS)return result;
    if(!n&&!previous)return HENKA_SUCCESS;
    /* One allocation-free geometry publication, plus a reserved scene
     * revision for normal retirement. No scene update interleaves upload. */
    if(!henka_scene_has_render_revision_capacity(p->scene,2U))return HENKA_ERROR_LIMIT;
    if(!n)
    {
        result=henka_scene_clear_entity_mesh(p->scene,p->entity);
        if(result==HENKA_SUCCESS)result=henka_mesh_stream_submit(p->stream,NULL,0,NULL,0);
    }
    else
    {
        result=henka_mesh_stream_submit(p->stream,p->vertices,n*4U,p->indices,n*6U);
        if(result!=HENKA_SUCCESS)return result;
        const henka_scene_geometry_change change={p->entity,henka_mesh_stream_get_mesh(p->stream),bounds};
        result=henka_scene_set_geometry_batch(p->scene,&change,1U);
    }
    /* If an unforeseen backend/scene failure happens after upload, never
     * overwrite the still borrowed previous buffer or render a fake frame. */
    if(result!=HENKA_SUCCESS)p->faulted=true;
    return result;
}
henka_result plume_render_destroy(plume_render** owned)
{
    if(!owned)return HENKA_ERROR_INVALID_ARGUMENT;
    plume_render* p=*owned;if(!p)return HENKA_SUCCESS;
    henka_mesh* ignored=NULL;
    if(henka_scene_get_entity_mesh(p->scene,p->entity,&ignored)==HENKA_SUCCESS)
    {
        if(!henka_scene_has_render_revision_capacity(p->scene,1U))return HENKA_ERROR_LIMIT;
        henka_scene_destroy_entity(p->scene,p->entity);
        if(henka_scene_get_entity_mesh(p->scene,p->entity,&ignored)==HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_STATE;
    }
    free_resources(p);*owned=NULL;return HENKA_SUCCESS;
}
void plume_render_destroy_after_scene_retired(plume_render** owned)
{
    if(!owned)return;
    free_resources(*owned);*owned=NULL;
}

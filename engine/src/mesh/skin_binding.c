#include <henka/skin_binding.h>
#include <henka/memory.h>

#include <float.h>
#include <math.h>
#include <string.h>

struct henka_skin_binding
{
    henka_authoring_mesh* rest;
    henka_skeleton skeleton;
    henka_skin_weights* weights;
    size_t capacity;
};

static bool skin_float(double v,float* out)
{
    if (!isfinite(v) || fabs(v)>FLT_MAX) return false;
    *out=(float)v;
    return true;
}

static double skin_distance_squared(henka_vec3 a,henka_vec3 b)
{
    const double x=(double)a.x-b.x,y=(double)a.y-b.y,z=(double)a.z-b.z;
    return x*x+y*y+z*z;
}

static double skin_segment_distance(henka_vec3 point,const henka_mat4* m,float length)
{
    const double p[3]={(double)point.x-m->m[12],(double)point.y-m->m[13],(double)point.z-m->m[14]};
    const double d[3]={m->m[4],m->m[5],m->m[6]};
    const double norm=d[0]*d[0]+d[1]*d[1]+d[2]*d[2];
    const double projection=(p[0]*d[0]+p[1]*d[1]+p[2]*d[2])/norm;
    const double t=fmin((double)length,fmax(0.0,projection));
    const double x=p[0]-t*d[0],y=p[1]-t*d[1],z=p[2]-t*d[2];
    return x*x+y*y+z*z;
}

static henka_result skin_normalize(const henka_skin_weights* input,size_t bones,
    henka_skin_weights* out)
{
    if (!input || !out || !input->count || input->count>HENKA_SKIN_MAX_INFLUENCES)
        return HENKA_ERROR_INVALID_ARGUMENT;
    double sum=0.0;
    henka_skin_weights candidate={0};
    candidate.count=input->count;
    for (size_t i=0U;i<input->count;++i)
    {
        const uint32_t bone=input->bone[i];
        const float w=input->weight[i];
        if (bone>=bones || !isfinite(w) || !(w>0.0f)) return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0U;j<i;++j)
            if (input->bone[j]==bone) return HENKA_ERROR_INVALID_ARGUMENT;
        sum+=w;
        size_t j=i;
        while (j>0U && candidate.bone[j-1U]>bone)
        {
            candidate.bone[j]=candidate.bone[j-1U];
            candidate.weight[j]=candidate.weight[j-1U];
            --j;
        }
        candidate.bone[j]=bone;
        candidate.weight[j]=w;
    }
    for (size_t i=0U;i<candidate.count;++i)
    {
        candidate.weight[i]=(float)((double)candidate.weight[i]/sum);
        if (!(candidate.weight[i]>0.0f)) return HENKA_ERROR_NUMERIC_RANGE;
    }
    *out=candidate;
    return HENKA_SUCCESS;
}

static henka_result skin_auto_weights(henka_vec3 point,const henka_skeleton* s,
    const henka_skeleton_palette* palette,size_t maximum,henka_skin_weights* out)
{
    double distance[HENKA_SKIN_MAX_INFLUENCES];
    uint32_t indices[HENKA_SKIN_MAX_INFLUENCES];
    size_t count=0U;
    for (size_t i=0U;i<s->count;++i)
    {
        const double d=skin_segment_distance(point,&palette->rest_global[i],s->bones[i].length);
        if (!isfinite(d) || d<0.0) return HENKA_ERROR_NUMERIC_RANGE;
        size_t at=count;
        while (at>0U && d<distance[at-1U]) --at;
        if (at>=maximum) continue;
        if (count<maximum) ++count;
        for (size_t j=count-1U;j>at;--j)
        {
            indices[j]=indices[j-1U];
            distance[j]=distance[j-1U];
        }
        indices[at]=(uint32_t)i;
        distance[at]=d;
    }
    if (!count) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skin_weights weights={0};
    for (size_t i=0U;i<count;++i)
    {
        if (distance[0]==0.0 && distance[i]!=0.0) break;
        const double relative=distance[0]==0.0?1.0:distance[0]/distance[i];
        const float w=(float)relative;
        if (!(w>0.0f)) continue;
        const size_t at=weights.count++;
        weights.bone[at]=indices[i];
        weights.weight[at]=w;
    }
    return skin_normalize(&weights,s->count,out);
}

henka_result henka_skin_binding_create(const henka_authoring_mesh* source,
    const henka_skeleton* skeleton,size_t maximum,henka_skin_binding** out)
{
    if (out) *out=NULL;
    if (!out || !henka_authoring_mesh_validate(source) || !henka_skeleton_validate(skeleton) ||
        !skeleton->count || !maximum || maximum>HENKA_SKIN_MAX_INFLUENCES ||
        !henka_authoring_mesh_get_counts(source).vertices) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton_palette palette;
    henka_result r=henka_skeleton_evaluate(skeleton,NULL,&palette);
    if (r!=HENKA_SUCCESS) return r;
    henka_skin_binding* binding=henka_calloc(1U,sizeof(*binding));
    if (!binding) return HENKA_ERROR_OUT_OF_MEMORY;
    binding->skeleton=*skeleton;
    binding->capacity=henka_authoring_mesh_get_desc(source).max_vertices;
    binding->weights=henka_calloc(binding->capacity,sizeof(*binding->weights));
    if (!binding->weights) r=HENKA_ERROR_OUT_OF_MEMORY;
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_clone(source,&binding->rest);
    for (size_t i=0U;i<binding->capacity && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(binding->rest,id);
        r=skin_auto_weights(v->position,&binding->skeleton,&palette,maximum,&binding->weights[i]);
    }
    if (r!=HENKA_SUCCESS) {henka_skin_binding_destroy(binding);return r;}
    *out=binding;
    return HENKA_SUCCESS;
}

void henka_skin_binding_destroy(henka_skin_binding* binding)
{
    if (!binding) return;
    henka_authoring_mesh_destroy(binding->rest);
    henka_free(binding->weights);
    henka_free(binding);
}

const henka_skeleton* henka_skin_binding_get_skeleton(const henka_skin_binding* binding)
{return binding?&binding->skeleton:NULL;}

const henka_authoring_mesh* henka_skin_binding_get_rest_mesh(const henka_skin_binding* binding)
{return binding?binding->rest:NULL;}

static henka_result skin_slot(const henka_skin_binding* binding,
    henka_authoring_vertex_id vertex,size_t* slot)
{
    if (!binding || !slot ||
        henka_authoring_mesh_get_vertex_slot(binding->rest,vertex,slot)!=HENKA_SUCCESS ||
        *slot>=binding->capacity) return HENKA_ERROR_INVALID_ARGUMENT;
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_set_weights(henka_skin_binding* binding,
    henka_authoring_vertex_id vertex,const henka_skin_weights* weights)
{
    size_t slot;
    henka_result r=skin_slot(binding,vertex,&slot);
    if (r!=HENKA_SUCCESS) return r;
    return skin_normalize(weights,binding->skeleton.count,&binding->weights[slot]);
}

henka_result henka_skin_binding_get_weights(const henka_skin_binding* binding,
    henka_authoring_vertex_id vertex,henka_skin_weights* out)
{
    size_t slot;
    if (!out || skin_slot(binding,vertex,&slot)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out=binding->weights[slot];
    return HENKA_SUCCESS;
}

static bool skin_weights_equal(const henka_skin_weights* a,const henka_skin_weights* b)
{
    if (a->count!=b->count) return false;
    for (size_t i=0U;i<a->count;++i)
        if (a->bone[i]!=b->bone[i] || a->weight[i]!=b->weight[i]) return false;
    return true;
}

static henka_result skin_paint_weights(const henka_skin_weights* source,size_t bones,
    uint32_t selected,double alpha,float target,henka_skin_weights* out)
{
    *out=*source;
    if (!(alpha>0.0)) return HENKA_SUCCESS;
    double old=0.0,others_sum=0.0;
    henka_skin_weights others={0};
    for (size_t i=0U;i<source->count;++i)
    {
        if (source->bone[i]==selected) {old=source->weight[i];continue;}
        const size_t j=others.count++;
        others.bone[j]=source->bone[i];
        others.weight[j]=source->weight[i];
        others_sum+=source->weight[i];
    }
    const double total=old+others_sum;
    old/=total;
    const double next=fmin(1.0,fmax(0.0,old+alpha*((double)target-old)));
    if (next==old || (others.count==0U && next<1.0)) return HENKA_SUCCESS;
    /* Reserve a slot for the selected joint if its target remains nonzero. */
    if (next>0.0 && others.count==HENKA_SKIN_MAX_INFLUENCES)
    {
        size_t drop=0U;
        for (size_t i=1U;i<others.count;++i)
            if (others.weight[i]<others.weight[drop] ||
                (others.weight[i]==others.weight[drop] && others.bone[i]>others.bone[drop])) drop=i;
        others_sum-=others.weight[drop];
        for (size_t i=drop;i+1U<others.count;++i)
        {others.bone[i]=others.bone[i+1U];others.weight[i]=others.weight[i+1U];}
        --others.count;
    }
    henka_skin_weights candidate={0};
    if (next>0.0)
    {
        const float w=(float)next;
        if (w>0.0f)
        {
            candidate.bone[0]=selected;candidate.weight[0]=w;candidate.count=1U;
        }
    }
    if (next<1.0 && others_sum>0.0)
        for (size_t i=0U;i<others.count;++i)
        {
            const float w=(float)((1.0-next)*(double)others.weight[i]/others_sum);
            if (!(w>0.0f)) continue;
            const size_t j=candidate.count++;
            candidate.bone[j]=others.bone[i];candidate.weight[j]=w;
        }
    return skin_normalize(&candidate,bones,out);
}

henka_result henka_skin_binding_paint(henka_skin_binding* binding,const henka_skin_brush* brush,
    size_t* out_changed)
{
    if (out_changed) *out_changed=0U;
    if (!binding || !brush || brush->bone>=binding->skeleton.count ||
        !isfinite(brush->center.x) || !isfinite(brush->center.y) || !isfinite(brush->center.z) ||
        !isfinite(brush->radius) || !(brush->radius>0.0f) ||
        !isfinite(brush->strength) || brush->strength<0.0f || brush->strength>1.0f ||
        !isfinite(brush->target) || brush->target<0.0f || brush->target>1.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (brush->strength==0.0f) return HENKA_SUCCESS;
    henka_skin_weights* candidate=henka_calloc(binding->capacity,sizeof(*candidate));
    if (!candidate) return HENKA_ERROR_OUT_OF_MEMORY;
    memcpy(candidate,binding->weights,binding->capacity*sizeof(*candidate));
    size_t changed=0U;
    henka_result r=HENKA_SUCCESS;
    const double radius2=(double)brush->radius*brush->radius;
    for (size_t i=0U;i<binding->capacity && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 p=henka_authoring_mesh_get_vertex(binding->rest,id)->position;
        const double distance2=skin_distance_squared(p,brush->center);
        if (distance2>=radius2) continue;
        const double t=1.0-sqrt(distance2/radius2);
        const double alpha=brush->strength*t*t*(3.0-2.0*t);
        r=skin_paint_weights(&binding->weights[i],binding->skeleton.count,
            brush->bone,alpha,brush->target,&candidate[i]);
        if (r==HENKA_SUCCESS && !skin_weights_equal(&candidate[i],&binding->weights[i])) ++changed;
    }
    if (r==HENKA_SUCCESS && changed)
    {
        henka_free(binding->weights);
        binding->weights=candidate;
        candidate=NULL;
    }
    henka_free(candidate);
    if (r==HENKA_SUCCESS && out_changed) *out_changed=changed;
    return r;
}

henka_result henka_skin_binding_evaluate(const henka_skin_binding* binding,
    const henka_skeleton_pose* pose,henka_authoring_mesh** out)
{
    if (out) *out=NULL;
    if (!binding || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton_palette palette;
    henka_result r=henka_skeleton_evaluate(&binding->skeleton,pose,&palette);
    if (r!=HENKA_SUCCESS) return r;
    henka_authoring_mesh* candidate=NULL;
    r=henka_authoring_mesh_clone(binding->rest,&candidate);
    for (size_t i=0U;pose && i<binding->capacity && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 v=henka_authoring_mesh_get_vertex(binding->rest,id)->position;
        const henka_skin_weights* w=&binding->weights[i];
        double p[3]={0.0,0.0,0.0},sum=0.0;
        for (size_t j=0U;j<w->count;++j)
        {
            const henka_mat4* m=&palette.skin[w->bone[j]];
            const double weight=w->weight[j];
            for (size_t k=0U;k<3U;++k)
                p[k]+=weight*((double)m->m[k]*v.x+(double)m->m[4U+k]*v.y+
                    (double)m->m[8U+k]*v.z+m->m[12U+k]);
            sum+=weight;
        }
        henka_vec3 next;
        if (!(sum>0.0) || !skin_float(p[0]/sum,&next.x) ||
            !skin_float(p[1]/sum,&next.y) || !skin_float(p[2]/sum,&next.z))
            r=HENKA_ERROR_NUMERIC_RANGE;
        else r=henka_authoring_mesh_set_vertex_position(candidate,id,next);
    }
    if (r==HENKA_SUCCESS && !henka_authoring_mesh_validate(candidate)) r=HENKA_ERROR_INVALID_ARGUMENT;
    if (r!=HENKA_SUCCESS) {henka_authoring_mesh_destroy(candidate);return r;}
    *out=candidate;
    return HENKA_SUCCESS;
}

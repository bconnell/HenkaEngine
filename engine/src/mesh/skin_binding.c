#include <henka/skin_binding.h>
#include <henka/memory.h>
#include "authoring_mesh_stream.h"
#include "../core/persistence_stream.h"
#include "../core/checked.h"

#include <float.h>
#include <math.h>
#include <string.h>

typedef struct skin_weight_delta
{
    size_t slot;
    henka_skin_weights weights;
} skin_weight_delta;

typedef struct skin_weight_history_entry
{
    henka_skin_weights* full;
    skin_weight_delta* delta;
    size_t count;
} skin_weight_history_entry;

struct henka_skin_binding
{
    henka_authoring_mesh* rest;
    henka_skeleton skeleton;
    henka_skin_weights* weights;
    size_t capacity;
    henka_skin_weights* edit_before;
    skin_weight_history_entry* history;
    size_t history_count;
    size_t history_cursor;
    size_t history_capacity;
    size_t history_payload_bytes;
};

static bool skin_weights_equal(const henka_skin_weights* a,const henka_skin_weights* b);

static void skin_history_trim(henka_skin_binding* binding,size_t keep)
{
    while (binding->history_count>keep)
    {
        --binding->history_count;
        skin_weight_history_entry* entry=&binding->history[binding->history_count];
        binding->history_payload_bytes-=entry->delta?
            entry->count*sizeof(*entry->delta):binding->capacity*sizeof(*binding->weights);
        henka_free(entry->delta);
        henka_free(entry->full);
        *entry=(skin_weight_history_entry){0};
    }
    if (binding->history_cursor>keep) binding->history_cursor=keep;
}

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
    henka_free(binding->edit_before);
    skin_history_trim(binding,0U);
    henka_free(binding->history);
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
    henka_skin_weights candidate;
    r=skin_normalize(weights,binding->skeleton.count,&candidate);
    if (r==HENKA_SUCCESS && !skin_weights_equal(&candidate,&binding->weights[slot]))
    {
        if (!binding->edit_before) skin_history_trim(binding,0U);
        binding->weights[slot]=candidate;
    }
    return r;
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
        if (!binding->edit_before) skin_history_trim(binding,0U);
        henka_free(binding->weights);
        binding->weights=candidate;
        candidate=NULL;
    }
    henka_free(candidate);
    if (r==HENKA_SUCCESS && out_changed) *out_changed=changed;
    return r;
}

bool henka_skin_binding_weight_edit_active(const henka_skin_binding* binding)
{return binding && binding->edit_before;}

bool henka_skin_binding_can_undo_weights(const henka_skin_binding* binding)
{return binding && !binding->edit_before && binding->history_cursor>0U;}

bool henka_skin_binding_can_redo_weights(const henka_skin_binding* binding)
{return binding && !binding->edit_before && binding->history_cursor<binding->history_count;}

henka_skin_weight_history_info henka_skin_binding_get_weight_history_info(const henka_skin_binding* binding)
{
    henka_skin_weight_history_info info={0};
    if (binding)
    {
        info.undo_steps=binding->history_cursor;
        info.redo_steps=binding->history_count-binding->history_cursor;
        info.payload_bytes=binding->history_payload_bytes;
        info.metadata_bytes=binding->history_capacity*sizeof(*binding->history);
        info.pending_snapshot_bytes=binding->edit_before?
            binding->capacity*sizeof(*binding->weights):0U;
    }
    return info;
}

henka_result henka_skin_binding_clear_weight_history(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (binding->edit_before) return HENKA_ERROR_INVALID_STATE;
    skin_history_trim(binding,0U);
    henka_free(binding->history);
    binding->history=NULL;
    binding->history_capacity=0U;
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_begin_weight_edit(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (binding->edit_before) return HENKA_ERROR_INVALID_STATE;
    size_t bytes,required;
    if (!binding->capacity ||
        !henka_checked_size_multiply(binding->capacity,sizeof(*binding->weights),&bytes) ||
        !henka_checked_size_add(binding->history_cursor,1U,&required))
        return HENKA_ERROR_LIMIT;

    /* Reserve the full fallback record before any weight can change. */
    henka_skin_weights* before=henka_malloc(bytes);
    if (!before) return HENKA_ERROR_OUT_OF_MEMORY;
    if (required>binding->history_capacity)
    {
        size_t capacity,metadata_bytes;
        if (!henka_checked_capacity(binding->history_capacity,required,8U,
                SIZE_MAX/sizeof(*binding->history),&capacity) ||
            !henka_checked_size_multiply(capacity,sizeof(*binding->history),&metadata_bytes))
        {
            henka_free(before);
            return HENKA_ERROR_LIMIT;
        }
        skin_weight_history_entry* next=henka_realloc(binding->history,metadata_bytes);
        if (!next)
        {
            henka_free(before);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        binding->history=next;
        binding->history_capacity=capacity;
    }
    memcpy(before,binding->weights,bytes);
    binding->edit_before=before;
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_commit_weight_edit(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!binding->edit_before) return HENKA_ERROR_INVALID_STATE;
    size_t changed=0U;
    for (size_t i=0U;i<binding->capacity;++i)
        if (!skin_weights_equal(&binding->weights[i],&binding->edit_before[i])) ++changed;
    if (!changed)
    {
        henka_free(binding->edit_before);
        binding->edit_before=NULL;
        return HENKA_SUCCESS;
    }
    skin_weight_history_entry entry={0};
    size_t stored_bytes=binding->capacity*sizeof(*binding->weights);
    size_t delta_bytes;
    if (henka_checked_size_multiply(changed,sizeof(*entry.delta),&delta_bytes) &&
        delta_bytes<stored_bytes)
    {
        entry.delta=henka_malloc(delta_bytes);
        if (entry.delta)
        {
            for (size_t i=0U;i<binding->capacity;++i)
                if (!skin_weights_equal(&binding->weights[i],&binding->edit_before[i]))
                    entry.delta[entry.count++]=(skin_weight_delta){i,binding->edit_before[i]};
            stored_bytes=delta_bytes;
        }
    }
    if (entry.delta) henka_free(binding->edit_before);
    else entry.full=binding->edit_before;
    skin_history_trim(binding,binding->history_cursor);
    binding->history[binding->history_count++]=entry;
    binding->history_payload_bytes+=stored_bytes;
    binding->history_cursor=binding->history_count;
    binding->edit_before=NULL;
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_cancel_weight_edit(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!binding->edit_before) return HENKA_ERROR_INVALID_STATE;
    henka_free(binding->weights);
    binding->weights=binding->edit_before;
    binding->edit_before=NULL;
    return HENKA_SUCCESS;
}

static void skin_history_swap(henka_skin_binding* binding,size_t index)
{
    skin_weight_history_entry* entry=&binding->history[index];
    if (entry->delta)
    {
        for (size_t i=0U;i<entry->count;++i)
        {
            skin_weight_delta* delta=&entry->delta[i];
            const henka_skin_weights previous=binding->weights[delta->slot];
            binding->weights[delta->slot]=delta->weights;
            delta->weights=previous;
        }
    }
    else
    {
        henka_skin_weights* previous=binding->weights;
        binding->weights=entry->full;
        entry->full=previous;
    }
}

henka_result henka_skin_binding_undo_weights(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!henka_skin_binding_can_undo_weights(binding)) return HENKA_ERROR_INVALID_STATE;
    skin_history_swap(binding,--binding->history_cursor);
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_redo_weights(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!henka_skin_binding_can_redo_weights(binding)) return HENKA_ERROR_INVALID_STATE;
    skin_history_swap(binding,binding->history_cursor++);
    return HENKA_SUCCESS;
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

/* HSKN v1: little-endian words and IEEE binary32 fields, variable-length
 * validated joint names, embedded HAMS and stable vertex weight records. */
static bool skin_asset_platform(void)
{
    return sizeof(float)==sizeof(uint32_t) && FLT_RADIX==2 &&
        FLT_MANT_DIG==24 && FLT_MAX_EXP==128;
}

static bool skin_write_word(FILE* f,uint32_t value)
{
    unsigned char b[4];
    for (size_t i=0U;i<4U;++i) b[i]=(unsigned char)(value>>(8U*i));
    return fwrite(b,1U,sizeof(b),f)==sizeof(b);
}

static bool skin_read_word(FILE* f,uint32_t* value)
{
    unsigned char b[4];
    if (fread(b,1U,sizeof(b),f)!=sizeof(b)) return false;
    *value=0U;
    for (size_t i=0U;i<4U;++i) *value|=(uint32_t)b[i]<<(8U*i);
    return true;
}

static bool skin_write_float(FILE* f,float value)
{
    uint32_t bits=0U;
    memcpy(&bits,&value,sizeof(bits));
    return skin_write_word(f,bits);
}

static bool skin_read_float(FILE* f,float* value)
{
    uint32_t bits;
    if (!skin_read_word(f,&bits)) return false;
    memcpy(value,&bits,sizeof(bits));
    return isfinite(*value);
}

static bool skin_write_rig(FILE* f,const henka_skeleton* rig)
{
    if (!skin_write_word(f,(uint32_t)rig->count)) return false;
    for (size_t i=0U;i<rig->count;++i)
    {
        const henka_skeleton_bone* b=&rig->bones[i];
        const size_t n=strlen(b->name);
        if (!skin_write_word(f,(uint32_t)n) || fwrite(b->name,1U,n,f)!=n ||
            !skin_write_word(f,b->parent) || !skin_write_float(f,b->length) ||
            !skin_write_float(f,b->rest.position.x) || !skin_write_float(f,b->rest.position.y) ||
            !skin_write_float(f,b->rest.position.z) || !skin_write_float(f,b->rest.rotation.x) ||
            !skin_write_float(f,b->rest.rotation.y) || !skin_write_float(f,b->rest.rotation.z) ||
            !skin_write_float(f,b->rest.rotation.w)) return false;
    }
    return true;
}

static bool skin_read_rig(FILE* f,henka_skeleton* rig)
{
    uint32_t count;
    if (!skin_read_word(f,&count) || !count || count>HENKA_SKELETON_MAX_BONES) return false;
    *rig=(henka_skeleton){0};
    rig->count=count;
    for (size_t i=0U;i<rig->count;++i)
    {
        henka_skeleton_bone* b=&rig->bones[i];
        uint32_t n;
        b->rest=henka_transform_identity();
        if (!skin_read_word(f,&n) || !n || n>=HENKA_SKELETON_NAME_BYTES ||
            fread(b->name,1U,n,f)!=n || memchr(b->name,'\0',n) ||
            !skin_read_word(f,&b->parent) || !skin_read_float(f,&b->length) ||
            !skin_read_float(f,&b->rest.position.x) || !skin_read_float(f,&b->rest.position.y) ||
            !skin_read_float(f,&b->rest.position.z) || !skin_read_float(f,&b->rest.rotation.x) ||
            !skin_read_float(f,&b->rest.rotation.y) || !skin_read_float(f,&b->rest.rotation.z) ||
            !skin_read_float(f,&b->rest.rotation.w)) return false;
        b->name[n]='\0';
    }
    henka_skeleton_palette palette;
    return henka_skeleton_evaluate(rig,NULL,&palette)==HENKA_SUCCESS;
}

static bool skin_canonical_weights(const henka_skin_weights* w,size_t bones)
{
    if (!w->count || w->count>HENKA_SKIN_MAX_INFLUENCES) return false;
    double sum=0.0;
    for (size_t i=0U;i<w->count;++i)
    {
        if (w->bone[i]>=bones || (i && w->bone[i]<=w->bone[i-1U]) ||
            !isfinite(w->weight[i]) || !(w->weight[i]>0.0f)) return false;
        sum+=w->weight[i];
    }
    /* Preserve the stored binary32 values; do not normalize twice. */
    return fabs(sum-1.0)<=4.0*FLT_EPSILON;
}

static henka_result skin_write_asset(FILE* f,const void* context)
{
    const henka_skin_binding* binding=context;
    if (fwrite("HSKN",1U,4U,f)!=4U || !skin_write_word(f,1U) ||
        !skin_write_rig(f,&binding->skeleton)) return HENKA_ERROR_ASSET_SOURCE;
    henka_result r=henka_authoring_mesh_write_stream(binding->rest,f);
    if (r!=HENKA_SUCCESS) return r;
    const size_t count=henka_authoring_mesh_get_counts(binding->rest).vertices;
    if (!skin_write_word(f,(uint32_t)count)) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<binding->capacity;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const henka_skin_weights* w=&binding->weights[i];
        if (!skin_canonical_weights(w,binding->skeleton.count)) return HENKA_ERROR_INVALID_ARGUMENT;
        if (!skin_write_word(f,id) || !skin_write_word(f,(uint32_t)w->count))
            return HENKA_ERROR_ASSET_SOURCE;
        for (size_t j=0U;j<w->count;++j)
            if (!skin_write_word(f,w->bone[j]) || !skin_write_float(f,w->weight[j]))
                return HENKA_ERROR_ASSET_SOURCE;
    }
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_save_file(const henka_skin_binding* binding,const char* path)
{
    if (!binding || !skin_asset_platform() || !henka_skeleton_validate(&binding->skeleton) ||
        !binding->skeleton.count || !henka_authoring_mesh_validate(binding->rest))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (binding->edit_before) return HENKA_ERROR_INVALID_STATE;
    return henka_persistence_write_atomic_stream(path,skin_write_asset,binding);
}

static henka_result skin_read_asset(FILE* f,henka_skin_binding** out)
{
    char magic[4];
    uint32_t version;
    henka_skeleton rig;
    if (fread(magic,1U,4U,f)!=4U || memcmp(magic,"HSKN",4U)!=0 ||
        !skin_read_word(f,&version) || version!=1U || !skin_read_rig(f,&rig))
        return HENKA_ERROR_ASSET_SOURCE;
    henka_skin_binding* candidate=henka_calloc(1U,sizeof(*candidate));
    if (!candidate) return HENKA_ERROR_OUT_OF_MEMORY;
    candidate->skeleton=rig;
    henka_result r=henka_authoring_mesh_read_stream_new(f,false,&candidate->rest);
    if (r==HENKA_SUCCESS)
    {
        uint32_t count;
        const size_t vertices=henka_authoring_mesh_get_counts(candidate->rest).vertices;
        if (!skin_read_word(f,&count) || !count || count!=vertices) r=HENKA_ERROR_ASSET_SOURCE;
        else
        {
            candidate->capacity=henka_authoring_mesh_get_desc(candidate->rest).max_vertices;
            candidate->weights=henka_calloc(candidate->capacity,sizeof(*candidate->weights));
            if (!candidate->weights) r=HENKA_ERROR_OUT_OF_MEMORY;
        }
    }
    for (size_t i=0U;i<candidate->capacity && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id expected;
        if (henka_authoring_mesh_get_vertex_id_at(candidate->rest,i,&expected)!=HENKA_SUCCESS) continue;
        uint32_t id,count;
        if (!skin_read_word(f,&id) || id!=expected || !skin_read_word(f,&count) ||
            !count || count>HENKA_SKIN_MAX_INFLUENCES)
        {r=HENKA_ERROR_ASSET_SOURCE;break;}
        henka_skin_weights* w=&candidate->weights[i];
        w->count=count;
        for (size_t j=0U;j<w->count;++j)
        {
            if (!skin_read_word(f,&w->bone[j]) || !skin_read_float(f,&w->weight[j]))
            {r=HENKA_ERROR_ASSET_SOURCE;break;}
        }
        if (r==HENKA_SUCCESS && !skin_canonical_weights(w,rig.count))
            r=HENKA_ERROR_ASSET_SOURCE;
    }
    if (r==HENKA_SUCCESS && (fgetc(f)!=EOF || ferror(f))) r=HENKA_ERROR_ASSET_SOURCE;
    if (r!=HENKA_SUCCESS) {henka_skin_binding_destroy(candidate);return r;}
    *out=candidate;
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_load_file(const char* path,henka_skin_binding** out)
{
    if (!out || *out || !path || !path[0] || !skin_asset_platform())
        return HENKA_ERROR_INVALID_ARGUMENT;
    FILE* file=NULL;
#ifdef _WIN32
    if (fopen_s(&file,path,"rb")!=0) return HENKA_ERROR_ASSET_SOURCE;
#else
    file=fopen(path,"rb");
    if (!file) return HENKA_ERROR_ASSET_SOURCE;
#endif
    henka_skin_binding* candidate=NULL;
    henka_result r=skin_read_asset(file,&candidate);
    if (fclose(file)!=0 && r==HENKA_SUCCESS) r=HENKA_ERROR_ASSET_SOURCE;
    if (r==HENKA_SUCCESS) *out=candidate;
    else henka_skin_binding_destroy(candidate);
    return r;
}

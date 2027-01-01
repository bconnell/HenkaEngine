#include "skin_binding_internal.h"
#include <henka/memory.h>
#include <henka/resources.h>
#include "authoring_mesh_stream.h"
#include "../core/persistence_stream.h"
#include "../core/checked.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Immutable owned rows. Sparse first-touch history and undo/redo
 * transfer ownership without allocation or deep copying. */
typedef struct skin_weight_block
{
    size_t references;
    size_t count;
    henka_skin_influence* values;
} skin_weight_block;

/* The influence payload follows the header in the same allocation. */
_Static_assert(
    sizeof(skin_weight_block) % _Alignof(henka_skin_influence) == 0U,
    "Skin weight payload alignment");

typedef struct skin_weight_delta
{
    size_t slot;
    skin_weight_block* weights;
} skin_weight_delta;

typedef struct skin_weight_history_entry
{
    skin_weight_delta* delta;
    size_t count;
    size_t capacity;
} skin_weight_history_entry;

/* Derived index over the immutable rest source. Slot identities remain the
 * canonical weight ownership; the index is optional acceleration only. */
typedef struct skin_spatial_entry
{
    float coordinate;
    size_t slot;
} skin_spatial_entry;

struct henka_skin_binding
{
    henka_authoring_mesh* rest;
    henka_skeleton skeleton;
    skin_weight_block** weights;
    size_t capacity;
    skin_spatial_entry* spatial;
    size_t spatial_count;
    unsigned spatial_axis;
    unsigned spatial_axes;
    bool edit_active;
    skin_weight_history_entry pending;
    skin_weight_history_entry* history;
    size_t history_count;
    size_t history_cursor;
    size_t history_capacity;
    size_t history_payload_bytes;
    size_t influence_block_bytes;
};

static bool skin_block_bytes(size_t count,size_t* bytes)
{
    size_t payload;
    return henka_checked_size_multiply(count,sizeof(henka_skin_influence),&payload) &&
        henka_checked_size_add(sizeof(skin_weight_block),payload,bytes);
}

static henka_result skin_block_allocate(henka_skin_binding* binding,size_t count,
    skin_weight_block** out)
{
    size_t bytes,total;
    *out=NULL;
    if (!count || count>binding->skeleton.count || !skin_block_bytes(count,&bytes) ||
        !henka_checked_size_add(binding->influence_block_bytes,bytes,&total))
        return HENKA_ERROR_LIMIT;
    skin_weight_block* block=henka_malloc(bytes);
    if (!block) return HENKA_ERROR_OUT_OF_MEMORY;
    block->references=1U;
    block->count=count;
    block->values=(henka_skin_influence*)(void*)(block+1);
    binding->influence_block_bytes=total;
    *out=block;
    return HENKA_SUCCESS;
}

static void skin_block_release(henka_skin_binding* binding,skin_weight_block* block)
{
    if (block && --block->references==0U)
    {
        size_t bytes=0U;
        (void)skin_block_bytes(block->count,&bytes);
        binding->influence_block_bytes-=bytes;
        henka_free(block);
    }
}

static void skin_rows_release(henka_skin_binding* binding,skin_weight_block** rows)
{
    if (!rows) return;
    for (size_t i=0U;i<binding->capacity;++i) skin_block_release(binding,rows[i]);
    henka_free(rows);
}

static bool skin_weights_equal(const skin_weight_block* a,const skin_weight_block* b)
{
    if (a==b) return true;
    if (!a || !b || a->count!=b->count) return false;
    for (size_t i=0U;i<a->count;++i)
        if (a->values[i].bone!=b->values[i].bone ||
            a->values[i].weight!=b->values[i].weight) return false;
    return true;
}

static void skin_history_trim(henka_skin_binding* binding,size_t keep)
{
    while (binding->history_count>keep)
    {
        --binding->history_count;
        skin_weight_history_entry* entry=&binding->history[binding->history_count];
        binding->history_payload_bytes-=entry->capacity*sizeof(*entry->delta);
        for (size_t i=0U;i<entry->count;++i)
            skin_block_release(binding,entry->delta[i].weights);
        henka_free(entry->delta);
        *entry=(skin_weight_history_entry){0};
    }
    if (binding->history_cursor>keep) binding->history_cursor=keep;
}

static void skin_pending_release(henka_skin_binding* binding)
{
    for (size_t i=0U;i<binding->pending.count;++i)
        skin_block_release(binding,binding->pending.delta[i].weights);
    henka_free(binding->pending.delta);
    binding->pending=(skin_weight_history_entry){0};
}

static int skin_delta_compare(const void* left,const void* right)
{
    const skin_weight_delta* a=left;
    const skin_weight_delta* b=right;
    return a->slot<b->slot?-1:a->slot>b->slot?1:0;
}

static bool skin_pending_contains(const skin_weight_history_entry* entry,size_t slot)
{
    size_t low=0U,high=entry->count;
    while (low<high)
    {
        const size_t mid=low+(high-low)/2U;
        if (entry->delta[mid].slot<slot) low=mid+1U;
        else high=mid;
    }
    return low<entry->count && entry->delta[low].slot==slot;
}

/* Candidate rows are unique stable slots. Reserve every newly touched
 * original before publication; transfer the live reference on first touch. */
static henka_result skin_publish_rows(henka_skin_binding* binding,skin_weight_delta* candidate,
    size_t count)
{
    if (!count) return HENKA_SUCCESS;
    if (!binding->edit_active)
    {
        skin_history_trim(binding,0U);
        for (size_t i=0U;i<count;++i)
        {
            const size_t slot=candidate[i].slot;
            skin_block_release(binding,binding->weights[slot]);
            binding->weights[slot]=candidate[i].weights;
        }
        return HENKA_SUCCESS;
    }
    skin_weight_history_entry* pending=&binding->pending;
    if (count>1U) qsort(candidate,count,sizeof(*candidate),skin_delta_compare);
    size_t added=0U;
    for (size_t i=0U;i<count;++i)
        if (!skin_pending_contains(pending,candidate[i].slot)) ++added;
    size_t required;
    if (!henka_checked_size_add(pending->count,added,&required)) return HENKA_ERROR_LIMIT;
    if (required>pending->capacity)
    {
        size_t next,bytes,total;
        if (!henka_checked_array_capacity(pending->capacity,required,1U,
                sizeof(*pending->delta),binding->capacity,&next) ||
            !henka_checked_size_multiply(next,sizeof(*pending->delta),&bytes) ||
            !henka_checked_size_add(binding->history_payload_bytes,bytes,&total))
            return HENKA_ERROR_LIMIT;
        skin_weight_delta* grown=henka_realloc(pending->delta,bytes);
        if (!grown) return HENKA_ERROR_OUT_OF_MEMORY;
        pending->delta=grown;
        pending->capacity=next;
    }
    if (!added)
    {
        for (size_t i=0U;i<count;++i)
        {
            const size_t slot=candidate[i].slot;
            skin_block_release(binding,binding->weights[slot]);
            binding->weights[slot]=candidate[i].weights;
        }
        return HENKA_SUCCESS;
    }
    /* Merge backwards into reserved storage; publication cannot fail. */
    size_t old=pending->count,at=count,out=required;
    while (at)
    {
        const skin_weight_delta row=candidate[at-1U];
        if (old && pending->delta[old-1U].slot>row.slot)
        {
            pending->delta[--out]=pending->delta[--old];
            continue;
        }
        if (old && pending->delta[old-1U].slot==row.slot)
        {
            pending->delta[--out]=pending->delta[--old];
            skin_block_release(binding,binding->weights[row.slot]);
        }
        else pending->delta[--out]=(skin_weight_delta){row.slot,binding->weights[row.slot]};
        binding->weights[row.slot]=row.weights;
        --at;
    }
    pending->count=required;
    return HENKA_SUCCESS;
}

static bool skin_float(double v,float* out)
{
    if (!isfinite(v) || fabs(v)>FLT_MAX) return false;
    *out=(float)v;
    return true;
}

static float skin_axis(henka_vec3 point,unsigned axis)
{
    return axis==0U?point.x:axis==1U?point.y:point.z;
}

static int skin_spatial_compare(const void* left,const void* right)
{
    const skin_spatial_entry* a=left;
    const skin_spatial_entry* b=right;
    if (a->coordinate!=b->coordinate) return a->coordinate<b->coordinate?-1:1;
    return a->slot<b->slot?-1:a->slot>b->slot?1:0;
}

static void skin_spatial_build(henka_skin_binding* binding,unsigned axes)
{
    const size_t count=henka_authoring_mesh_get_counts(binding->rest).vertices;
    if (!count || count>SIZE_MAX/sizeof(skin_spatial_entry)) return;
    double low[3]={DBL_MAX,DBL_MAX,DBL_MAX};
    double high[3]={-DBL_MAX,-DBL_MAX,-DBL_MAX};
    for (size_t i=0U;i<binding->capacity;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(binding->rest,id);
        if (!v) return;
        for (unsigned axis=0U;axis<3U;++axis)
        {
            const double c=skin_axis(v->position,axis);
            if (!isfinite(c)) return;
            if (c<low[axis]) low[axis]=c;
            if (c>high[axis]) high[axis]=c;
        }
    }
    unsigned axis=0U;
    for (unsigned i=1U;i<3U;++i)
        if (high[i]-low[i]>high[axis]-low[axis]) axis=i;
    size_t entries,bytes;
    if (!henka_checked_size_multiply(count,axes,&entries) ||
        !henka_checked_size_multiply(entries,sizeof(skin_spatial_entry),&bytes)) return;
    skin_spatial_entry* index=henka_malloc(bytes);
    if (!index) return; /* Preserve the prior index or exact scan path. */
    size_t written=0U;
    for (size_t i=0U;i<binding->capacity;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(binding->rest,id);
        if (!v || written==count) {henka_free(index);return;}
        for (unsigned a=0U;a<axes;++a)
            index[(size_t)a*count+written]=(skin_spatial_entry){
                skin_axis(v->position,axes==3U?a:axis),i};
        ++written;
    }
    if (written!=count) {henka_free(index);return;}
    for (unsigned a=0U;a<axes;++a)
        qsort(index+(size_t)a*count,count,sizeof(*index),skin_spatial_compare);
    henka_free(binding->spatial);
    binding->spatial=index;
    binding->spatial_count=count;
    binding->spatial_axis=axis;
    binding->spatial_axes=axes;
}

/* Derived storage has no effect on the rest mesh, weights or history. */
static void skin_spatial_release(henka_skin_binding* binding)
{
    henka_free(binding->spatial);
    binding->spatial=NULL;
    binding->spatial_count=0U;
    binding->spatial_axes=0U;
    binding->spatial_axis=0U;
}

size_t henka_skin_binding_get_spatial_index_bytes(const henka_skin_binding* binding)
{
    if (!binding) return 0U;
    return binding->spatial_count*binding->spatial_axes*sizeof(skin_spatial_entry);
}

size_t henka_skin_binding_set_spatial_budget(henka_skin_binding* binding,size_t budget)
{
    if (!binding) return 0U;
    const size_t count=henka_authoring_mesh_get_counts(binding->rest).vertices;
    size_t one;
    if (!count || !henka_checked_size_multiply(count,sizeof(skin_spatial_entry),&one) || one>budget)
    {
        skin_spatial_release(binding);
        return 0U;
    }
    const unsigned desired=one<=budget/3U?3U:1U;
    if (binding->spatial_axes>desired) skin_spatial_release(binding);
    if (binding->spatial_axes<desired) skin_spatial_build(binding,desired);
    if (!binding->spatial_axes && desired==3U) skin_spatial_build(binding,1U);
    return henka_skin_binding_get_spatial_index_bytes(binding);
}

static bool skin_spatial_available(size_t* out)
{
    henka_system_resources resources={0};
    uint64_t available=0U;
    if (henka_system_resources_query(&resources)!=HENKA_SUCCESS ||
        !henka_system_resources_working_bytes(&resources,0U,&available)) return false;
    *out=available>SIZE_MAX?SIZE_MAX:(size_t)available;
    return true;
}

static void skin_spatial_initialize(henka_skin_binding* binding)
{
    size_t available;
    if (skin_spatial_available(&available))
        (void)henka_skin_binding_set_spatial_budget(binding,available);
    else skin_spatial_build(binding,1U);
}

static void skin_spatial_trim_pressure(henka_skin_binding* binding)
{
    size_t available;
    if (binding->spatial_axes && skin_spatial_available(&available) &&
        henka_skin_binding_get_spatial_index_bytes(binding)>available)
        (void)henka_skin_binding_set_spatial_budget(binding,available);
}

static size_t skin_spatial_bound(const skin_spatial_entry* index,size_t count,
    double value,bool upper)
{
    size_t low=0U,high=count;
    while (low<high)
    {
        const size_t middle=low+(high-low)/2U;
        const double coordinate=index[middle].coordinate;
        if (coordinate<value || (upper && coordinate==value)) low=middle+1U;
        else high=middle;
    }
    return low;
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

static int skin_compare_influences(const void* left,const void* right)
{
    const uint32_t a=((const henka_skin_influence*)left)->bone;
    const uint32_t b=((const henka_skin_influence*)right)->bone;
    return a<b?-1:a>b?1:0;
}

static henka_result skin_normalize_ordered(skin_weight_block* block,size_t bones)
{
    double sum=0.0;
    for (size_t i=0U;i<block->count;++i)
    {
        const henka_skin_influence value=block->values[i];
        if (value.bone>=bones || !isfinite(value.weight) || !(value.weight>0.0f) ||
            (i && block->values[i-1U].bone>=value.bone)) return HENKA_ERROR_INVALID_ARGUMENT;
        sum+=value.weight;
    }
    for (size_t i=0U;i<block->count;++i)
    {
        block->values[i].weight=(float)((double)block->values[i].weight/sum);
        if (!(block->values[i].weight>0.0f)) return HENKA_ERROR_NUMERIC_RANGE;
    }
    return HENKA_SUCCESS;
}

static henka_result skin_normalize_block(skin_weight_block* block,size_t bones)
{
    qsort(block->values,block->count,sizeof(*block->values),skin_compare_influences);
    return skin_normalize_ordered(block,bones);
}

static henka_result skin_normalize(henka_skin_binding* binding,const henka_skin_weights* input,
    skin_weight_block** out)
{
    *out=NULL;
    if (!input || !input->influences || !input->count ||
        input->count>binding->skeleton.count) return HENKA_ERROR_INVALID_ARGUMENT;
    skin_weight_block* candidate=NULL;
    henka_result r=skin_block_allocate(binding,input->count,&candidate);
    if (r!=HENKA_SUCCESS) return r;
    memcpy(candidate->values,input->influences,input->count*sizeof(*input->influences));
    r=skin_normalize_block(candidate,binding->skeleton.count);
    if (r!=HENKA_SUCCESS) skin_block_release(binding,candidate);
    else *out=candidate;
    return r;
}

typedef struct skin_nearest
{
    double distance;
    uint32_t bone;
} skin_nearest;

/* Max heap: the worst retained candidate is at the root. Distance and
 * stable bone index define a total order, including coincident segments. */
static bool skin_nearest_worse(skin_nearest a,skin_nearest b)
{
    return a.distance>b.distance || (a.distance==b.distance && a.bone>b.bone);
}

static henka_result skin_auto_weights(henka_skin_binding* binding,henka_vec3 point,
    const henka_skeleton_palette* palette,size_t maximum,skin_nearest* nearest,
    skin_weight_block** out)
{
    const henka_skeleton* s=&binding->skeleton;
    size_t count=0U;
    for (size_t i=0U;i<s->count;++i)
    {
        const double d=skin_segment_distance(point,&palette->rest_global[i],s->bones[i].length);
        if (!isfinite(d) || d<0.0) return HENKA_ERROR_NUMERIC_RANGE;
        const skin_nearest candidate={d,(uint32_t)i};
        if (count<maximum)
        {
            size_t at=count++;
            while (at>0U)
            {
                const size_t parent=(at-1U)/2U;
                if (!skin_nearest_worse(candidate,nearest[parent])) break;
                nearest[at]=nearest[parent];
                at=parent;
            }
            nearest[at]=candidate;
        }
        else if (skin_nearest_worse(nearest[0],candidate))
        {
            size_t at=0U;
            while (at<count/2U)
            {
                size_t child=at*2U+1U;
                if (child+1U<count && skin_nearest_worse(nearest[child+1U],nearest[child]))
                    ++child;
                if (!skin_nearest_worse(nearest[child],candidate)) break;
                nearest[at]=nearest[child];
                at=child;
            }
            nearest[at]=candidate;
        }
    }
    if (!count) return HENKA_ERROR_INVALID_ARGUMENT;
    double minimum=nearest[0].distance;
    for (size_t i=1U;i<count;++i)
        if (nearest[i].distance<minimum) minimum=nearest[i].distance;
    if (minimum==0.0)
    {
        size_t tied=0U;
        for (size_t i=0U;i<count;++i)
            if (nearest[i].distance==0.0) nearest[tied++]=nearest[i];
        count=tied;
    }
    skin_weight_block* block=NULL;
    henka_result r=skin_block_allocate(binding,count,&block);
    if (r!=HENKA_SUCCESS) return r;
    for (size_t i=0U;i<count;++i)
    {
        const double relative=minimum==0.0?1.0:minimum/nearest[i].distance;
        block->values[i]=(henka_skin_influence){nearest[i].bone,(float)relative};
        if (!(block->values[i].weight>0.0f))
        {
            skin_block_release(binding,block);
            return HENKA_ERROR_NUMERIC_RANGE;
        }
    }
    r=skin_normalize_block(block,s->count);
    if (r!=HENKA_SUCCESS) skin_block_release(binding,block);
    else *out=block;
    return r;
}

henka_result henka_skin_binding_create(const henka_authoring_mesh* source,
    const henka_skeleton* skeleton,size_t maximum,henka_skin_binding** out)
{
    if (out) *out=NULL;
    if (!out || !henka_authoring_mesh_validate(source) || !henka_skeleton_validate(skeleton) ||
        !skeleton->count || !maximum ||
        !henka_authoring_mesh_get_counts(source).vertices) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton_palette palette={0};
    henka_result r=henka_skeleton_evaluate(skeleton,NULL,&palette);
    if (r!=HENKA_SUCCESS) return r;
    henka_skin_binding* binding=henka_calloc(1U,sizeof(*binding));
    if (!binding) {henka_skeleton_palette_destroy(&palette);return HENKA_ERROR_OUT_OF_MEMORY;}
    r=henka_skeleton_clone(skeleton,&binding->skeleton);
    if (r!=HENKA_SUCCESS)
    {
        henka_skeleton_palette_destroy(&palette);
        henka_skin_binding_destroy(binding);
        return r;
    }
    if (maximum>skeleton->count) maximum=skeleton->count;
    skin_nearest* nearest=NULL;
    if (maximum>SIZE_MAX/sizeof(*nearest)) r=HENKA_ERROR_LIMIT;
    else
    {
        nearest=henka_malloc(maximum*sizeof(*nearest));
        if (!nearest) r=HENKA_ERROR_OUT_OF_MEMORY;
    }
    binding->capacity=henka_authoring_mesh_get_desc(source).max_vertices;
    if (r==HENKA_SUCCESS)
    {
        binding->weights=henka_calloc(binding->capacity,sizeof(*binding->weights));
        if (!binding->weights) r=HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_clone(source,&binding->rest);
    for (size_t i=0U;i<binding->capacity && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(binding->rest,id);
        r=skin_auto_weights(binding,v->position,&palette,maximum,nearest,&binding->weights[i]);
    }
    henka_free(nearest);
    henka_skeleton_palette_destroy(&palette);
    if (r!=HENKA_SUCCESS) {henka_skin_binding_destroy(binding);return r;}
    skin_spatial_initialize(binding);
    *out=binding;
    return HENKA_SUCCESS;
}

void henka_skin_binding_destroy(henka_skin_binding* binding)
{
    if (!binding) return;
    henka_authoring_mesh_destroy(binding->rest);
    skin_rows_release(binding,binding->weights);
    skin_pending_release(binding);
    skin_history_trim(binding,0U);
    henka_free(binding->history);
    henka_free(binding->spatial);
    henka_skeleton_destroy(&binding->skeleton);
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
    skin_weight_block* candidate=NULL;
    r=skin_normalize(binding,weights,&candidate);
    if (r==HENKA_SUCCESS && !skin_weights_equal(candidate,binding->weights[slot]))
    {
        skin_weight_delta delta={slot,candidate};
        r=skin_publish_rows(binding,&delta,1U);
        if (r==HENKA_SUCCESS) candidate=NULL;
    }
    skin_block_release(binding,candidate);
    return r;
}

henka_result henka_skin_binding_get_weights(const henka_skin_binding* binding,
    henka_authoring_vertex_id vertex,henka_skin_weights* out)
{
    size_t slot;
    if (!out || skin_slot(binding,vertex,&slot)!=HENKA_SUCCESS ||
        !binding->weights[slot]) return HENKA_ERROR_INVALID_ARGUMENT;
    const skin_weight_block* block=binding->weights[slot];
    *out=(henka_skin_weights){block->count,block->values};
    return HENKA_SUCCESS;
}

static henka_result skin_paint_weights(henka_skin_binding* binding,const skin_weight_block* source,
    uint32_t selected,double alpha,float target,skin_weight_block** out)
{
    *out=NULL;
    if (!(alpha>0.0)) return HENKA_SUCCESS;
    if (!source || !source->count) return HENKA_ERROR_INVALID_STATE;
    double old=0.0,others_sum=0.0;
    size_t others_count=0U;
    for (size_t i=0U;i<source->count;++i)
    {
        const henka_skin_influence value=source->values[i];
        if (value.bone==selected) old=value.weight;
        else {others_sum+=value.weight;++others_count;}
    }
    const double total=old+others_sum;
    old/=total;
    const double next=fmin(1.0,fmax(0.0,old+alpha*((double)target-old)));
    if (next==old || (!others_count && next<1.0)) return HENKA_SUCCESS;
    /* The count follows actual positive contributions, not a quota.
     * Adding a joint never discards another positive influence. */
    const size_t count=(next>0.0?1U:0U)+(next<1.0?others_count:0U);
    skin_weight_block* candidate=NULL;
    henka_result r=skin_block_allocate(binding,count,&candidate);
    if (r!=HENKA_SUCCESS) return r;
    size_t at=0U;
    bool inserted=false;
    /* The source row is already canonical. Insert the selected joint at
     * its ordered position rather than sorting every painted row again. */
    if (next<1.0 && others_sum>0.0)
        for (size_t i=0U;i<source->count;++i)
        {
            const henka_skin_influence value=source->values[i];
            if (value.bone==selected) continue;
            if (next>0.0 && !inserted && value.bone>selected)
            {
                candidate->values[at++]=(henka_skin_influence){selected,(float)next};
                inserted=true;
            }
            candidate->values[at++]=(henka_skin_influence){value.bone,
                (float)((1.0-next)*(double)value.weight/others_sum)};
        }
    if (next>0.0 && !inserted)
        candidate->values[at++]=(henka_skin_influence){selected,(float)next};
    if (at!=count)
    {
        skin_block_release(binding,candidate);
        return HENKA_ERROR_INVALID_STATE;
    }
    for (size_t i=0U;i<count;++i)
        if (!(candidate->values[i].weight>0.0f))
        {
            skin_block_release(binding,candidate);
            return HENKA_ERROR_NUMERIC_RANGE;
        }
    r=skin_normalize_ordered(candidate,binding->skeleton.count);
    if (r!=HENKA_SUCCESS || skin_weights_equal(candidate,source))
        skin_block_release(binding,candidate);
    else *out=candidate;
    return r;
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
    /* Prepare only changed rows. No live row or history is touched until
     * every candidate allocation and calculation has succeeded. */
    skin_weight_delta* candidate=NULL;
    size_t candidate_capacity=0U;
    henka_result r=HENKA_SUCCESS;
    size_t changed=0U;
    const double radius2=(double)brush->radius*brush->radius;
    size_t begin=0U,end=binding->capacity;
    const skin_spatial_entry* selected_index=NULL;
    for (unsigned a=0U;a<binding->spatial_axes;++a)
    {
        const skin_spatial_entry* index=binding->spatial+(size_t)a*binding->spatial_count;
        const unsigned axis=binding->spatial_axes==3U?a:binding->spatial_axis;
        const double center=skin_axis(brush->center,axis);
        const size_t low=skin_spatial_bound(index,binding->spatial_count,
            center-(double)brush->radius,false);
        const size_t high=skin_spatial_bound(index,binding->spatial_count,
            center+(double)brush->radius,true);
        if (!selected_index || high-low<end-begin)
        {
            selected_index=index;
            begin=low;
            end=high;
        }
    }
    for (size_t entry=begin;entry<end && r==HENKA_SUCCESS;++entry)
    {
        const size_t i=selected_index?selected_index[entry].slot:entry;
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 p=henka_authoring_mesh_get_vertex(binding->rest,id)->position;
        const double distance2=skin_distance_squared(p,brush->center);
        if (distance2>=radius2) continue;
        const double t=1.0-sqrt(distance2/radius2);
        const double alpha=brush->strength*t*t*(3.0-2.0*t);
        skin_weight_block* painted=NULL;
        r=skin_paint_weights(binding,binding->weights[i],brush->bone,alpha,brush->target,&painted);
        if (r==HENKA_SUCCESS && painted)
        {
            if (changed==candidate_capacity)
            {
                size_t next;
                if (!henka_checked_array_capacity(candidate_capacity,changed+1U,
                    16U,sizeof(*candidate),binding->capacity,&next))
                    r=HENKA_ERROR_LIMIT;
                else
                {
                    skin_weight_delta* grown=henka_realloc(candidate,next*sizeof(*candidate));
                    if (!grown) r=HENKA_ERROR_OUT_OF_MEMORY;
                    else {candidate=grown;candidate_capacity=next;}
                }
            }
            if (r==HENKA_SUCCESS)
                candidate[changed++]=(skin_weight_delta){i,painted};
            else skin_block_release(binding,painted);
        }
    }
    if (r==HENKA_SUCCESS) r=skin_publish_rows(binding,candidate,changed);
    if (r!=HENKA_SUCCESS)
        for (size_t i=0U;i<changed;++i)
            skin_block_release(binding,candidate[i].weights);
    henka_free(candidate);
    if (r==HENKA_SUCCESS && out_changed) *out_changed=changed;
    return r;
}

bool henka_skin_binding_weight_edit_active(const henka_skin_binding* binding)
{return binding && binding->edit_active;}

bool henka_skin_binding_can_undo_weights(const henka_skin_binding* binding)
{return binding && !binding->edit_active && binding->history_cursor>0U;}

bool henka_skin_binding_can_redo_weights(const henka_skin_binding* binding)
{return binding && !binding->edit_active && binding->history_cursor<binding->history_count;}

henka_skin_weight_history_info henka_skin_binding_get_weight_history_info(const henka_skin_binding* binding)
{
    henka_skin_weight_history_info info={0};
    if (binding)
    {
        info.undo_steps=binding->history_cursor;
        info.redo_steps=binding->history_count-binding->history_cursor;
        info.payload_bytes=binding->history_payload_bytes;
        info.metadata_bytes=binding->history_capacity*sizeof(*binding->history);
        info.pending_snapshot_bytes=binding->pending.capacity*sizeof(*binding->pending.delta);
        info.influence_block_bytes=binding->influence_block_bytes;
    }
    return info;
}

henka_result henka_skin_binding_clear_weight_history(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (binding->edit_active) return HENKA_ERROR_INVALID_STATE;
    skin_history_trim(binding,0U);
    henka_free(binding->history);
    binding->history=NULL;
    binding->history_capacity=0U;
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_begin_weight_edit(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (binding->edit_active) return HENKA_ERROR_INVALID_STATE;
    size_t required;
    if (!henka_checked_size_add(binding->history_cursor,1U,&required))
        return HENKA_ERROR_LIMIT;
    if (required>binding->history_capacity)
    {
        size_t capacity,metadata_bytes;
        if (!henka_checked_capacity(binding->history_capacity,required,8U,
                SIZE_MAX/sizeof(*binding->history),&capacity) ||
            !henka_checked_size_multiply(capacity,sizeof(*binding->history),&metadata_bytes))
            return HENKA_ERROR_LIMIT;
        skin_weight_history_entry* next=henka_realloc(binding->history,metadata_bytes);
        if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
        binding->history=next;
        binding->history_capacity=capacity;
    }
    /* Query once at stroke entry; never rebuild on individual dabs. */
    skin_spatial_trim_pressure(binding);
    binding->edit_active=true;
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_commit_weight_edit(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!binding->edit_active) return HENKA_ERROR_INVALID_STATE;
    skin_weight_history_entry* pending=&binding->pending;
    size_t changed=0U;
    for (size_t i=0U;i<pending->count;++i)
    {
        const skin_weight_delta row=pending->delta[i];
        if (skin_weights_equal(binding->weights[row.slot],row.weights))
            skin_block_release(binding,row.weights);
        else pending->delta[changed++]=row;
    }
    pending->count=changed;
    if (!changed) skin_pending_release(binding);
    else
    {
        skin_history_trim(binding,binding->history_cursor);
        binding->history[binding->history_count++]=*pending;
        binding->history_payload_bytes+=pending->capacity*sizeof(*pending->delta);
        binding->history_cursor=binding->history_count;
        *pending=(skin_weight_history_entry){0};
    }
    binding->edit_active=false;
    return HENKA_SUCCESS;
}

henka_result henka_skin_binding_cancel_weight_edit(henka_skin_binding* binding)
{
    if (!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!binding->edit_active) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0U;i<binding->pending.count;++i)
    {
        skin_weight_delta* row=&binding->pending.delta[i];
        skin_block_release(binding,binding->weights[row->slot]);
        binding->weights[row->slot]=row->weights;
        row->weights=NULL;
    }
    skin_pending_release(binding);
    binding->edit_active=false;
    return HENKA_SUCCESS;
}

static void skin_history_swap(henka_skin_binding* binding,size_t index)
{
    skin_weight_history_entry* entry=&binding->history[index];
    for (size_t i=0U;i<entry->count;++i)
    {
        skin_weight_delta* delta=&entry->delta[i];
        skin_weight_block* previous=binding->weights[delta->slot];
        binding->weights[delta->slot]=delta->weights;
        delta->weights=previous;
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
    henka_skeleton_palette palette={0};
    henka_result r=henka_skeleton_evaluate(&binding->skeleton,pose,&palette);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_skin_binding_apply_evaluated_pose(binding,pose?&palette:NULL,out);
    henka_skeleton_palette_destroy(&palette);
    return r;
}

henka_result henka_skin_binding_apply_evaluated_pose(const henka_skin_binding* binding,
    const henka_skeleton_palette* palette,henka_authoring_mesh** out)
{
    if (out) *out=NULL;
    if (!binding || !out || (palette && (!palette->skin ||
        palette->count!=binding->skeleton.count))) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh* candidate=NULL;
    henka_result r=henka_authoring_mesh_clone(binding->rest,&candidate);
    for (size_t i=0U;palette && i<binding->capacity && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 v=henka_authoring_mesh_get_vertex(binding->rest,id)->position;
        const skin_weight_block* w=binding->weights[i];
        if (!w) {r=HENKA_ERROR_INVALID_STATE;break;}
        double p[3]={0.0,0.0,0.0},sum=0.0;
        for (size_t j=0U;j<w->count;++j)
        {
            const henka_mat4* m=&palette->skin[w->values[j].bone];
            const double weight=w->values[j].weight;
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

/* HSKN v1/v2: little-endian words and IEEE binary32 fields, variable-length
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

static henka_result skin_read_rig(FILE* f,henka_skeleton* rig)
{
    uint32_t count;
    if (!skin_read_word(f,&count) || !count) return HENKA_ERROR_ASSET_SOURCE;
    henka_skeleton candidate={0};
    henka_result r=HENKA_SUCCESS;
    for (size_t i=0U;i<(size_t)count;++i)
    {
        henka_skeleton_bone bone={0};
        henka_skeleton_bone* b=&bone;
        uint32_t n;
        b->rest=henka_transform_identity();
        if (!skin_read_word(f,&n) || !n || n>=sizeof(b->name) ||
            fread(b->name,1U,n,f)!=n || memchr(b->name,'\0',n) ||
            !skin_read_word(f,&b->parent) || !skin_read_float(f,&b->length) ||
            !skin_read_float(f,&b->rest.position.x) || !skin_read_float(f,&b->rest.position.y) ||
            !skin_read_float(f,&b->rest.position.z) || !skin_read_float(f,&b->rest.rotation.x) ||
            !skin_read_float(f,&b->rest.rotation.y) || !skin_read_float(f,&b->rest.rotation.z) ||
            !skin_read_float(f,&b->rest.rotation.w))
        {r=HENKA_ERROR_ASSET_SOURCE;break;}
        b->name[n]='\0';
        r=henka_skeleton_reserve(&candidate,i+1U);
        if (r!=HENKA_SUCCESS) break;
        candidate.bones[candidate.count++]=bone;
    }
    henka_skeleton_palette palette={0};
    if (r==HENKA_SUCCESS)
    {
        r=henka_skeleton_evaluate(&candidate,NULL,&palette);
        if (r!=HENKA_SUCCESS && r!=HENKA_ERROR_OUT_OF_MEMORY && r!=HENKA_ERROR_LIMIT)
            r=HENKA_ERROR_ASSET_SOURCE;
    }
    henka_skeleton_palette_destroy(&palette);
    if (r==HENKA_SUCCESS)
    {
        henka_skeleton_destroy(rig);
        *rig=candidate;
    }
    else henka_skeleton_destroy(&candidate);
    return r;
}

static bool skin_canonical_weights(const skin_weight_block* w,size_t bones)
{
    if (!w || !w->count || w->count>bones) return false;
    double sum=0.0;
    for (size_t i=0U;i<w->count;++i)
    {
        if (w->values[i].bone>=bones || (i && w->values[i].bone<=w->values[i-1U].bone) ||
            !isfinite(w->values[i].weight) || !(w->values[i].weight>0.0f)) return false;
        sum+=w->values[i].weight;
    }
    /* Preserve the stored binary32 values; do not normalize twice. */
    return fabs(sum-1.0)<=4.0*FLT_EPSILON;
}

/* Both formats use the same ordered HSKN weight records. Settings use
 * fixed-width hexadecimal words in chunks below the settings value limit.
 * The chunk boundary never constrains vertex or influence counts. */
enum { SKIN_CHUNK_BYTES = 752 };
typedef struct skin_weight_stream
{
    FILE* file;
    henka_settings* output;
    const henka_settings* input;
    size_t index, offset;
    char buffer[SKIN_CHUNK_BYTES+1];
    const char* cursor;
    henka_result status;
} skin_weight_stream;

static bool skin_flush_chunk(skin_weight_stream* stream)
{
    char key[64];
    (void)snprintf(key,sizeof(key),"skin.words.%zu",stream->index++);
    stream->buffer[stream->offset]=0;
    stream->status=henka_settings_set_string(stream->output,key,stream->buffer);
    stream->offset=0;
    return stream->status==HENKA_SUCCESS;
}

static bool skin_put_word(skin_weight_stream* stream,uint32_t word)
{
    if (stream->file) return skin_write_word(stream->file,word);
    if (stream->offset==SKIN_CHUNK_BYTES && !skin_flush_chunk(stream)) return false;
    for (unsigned shift=32;shift;shift-=4)
        stream->buffer[stream->offset++]="0123456789abcdef"[(word>>(shift-4))&15U];
    return true;
}

static bool skin_take_word(skin_weight_stream* stream,uint32_t* word)
{
    if (stream->file) return skin_read_word(stream->file,word);
    if (!stream->cursor || !*stream->cursor)
    {
        char key[64];
        (void)snprintf(key,sizeof(key),"skin.words.%zu",stream->index++);
        stream->cursor=henka_settings_get_string(stream->input,key,NULL);
        if (!stream->cursor) return false;
    }
    uint32_t value=0;
    for (unsigned i=0;i<8;++i)
    {
        const char c=*stream->cursor++;
        if (c>='0' && c<='9') value=(value<<4)|(uint32_t)(c-'0');
        else if (c>='a' && c<='f') value=(value<<4)|(uint32_t)(c-'a'+10);
        else return false;
    }
    *word=value;
    return true;
}

static bool skin_put_weight(skin_weight_stream* stream,float weight)
{
    uint32_t word;
    memcpy(&word,&weight,sizeof(word));
    return skin_put_word(stream,word);
}

static bool skin_take_weight(skin_weight_stream* stream,float* weight)
{
    uint32_t word;
    if (!skin_take_word(stream,&word)) return false;
    memcpy(weight,&word,sizeof(word));
    return isfinite(*weight);
}

static henka_result skin_write_rows(skin_weight_stream* stream,const henka_skin_binding* binding)
{
    const size_t count=henka_authoring_mesh_get_counts(binding->rest).vertices;
    if (!skin_put_word(stream,(uint32_t)count)) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<binding->capacity;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(binding->rest,i,&id)!=HENKA_SUCCESS) continue;
        const skin_weight_block* w=binding->weights[i];
        if (!skin_canonical_weights(w,binding->skeleton.count)) return HENKA_ERROR_INVALID_ARGUMENT;
        if (!skin_put_word(stream,id) || !skin_put_word(stream,(uint32_t)w->count))
            return HENKA_ERROR_ASSET_SOURCE;
        for (size_t j=0U;j<w->count;++j)
            if (!skin_put_word(stream,w->values[j].bone) || !skin_put_weight(stream,w->values[j].weight))
                return HENKA_ERROR_ASSET_SOURCE;
    }
    return HENKA_SUCCESS;
}

static henka_result skin_read_rows(skin_weight_stream* stream,henka_skin_binding* candidate,uint32_t version)
{
    henka_result r=HENKA_SUCCESS;
    if (r==HENKA_SUCCESS)
    {
        uint32_t count;
        const size_t vertices=henka_authoring_mesh_get_counts(candidate->rest).vertices;
        if (!skin_take_word(stream,&count) || !count || count!=vertices) r=HENKA_ERROR_ASSET_SOURCE;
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
        if (!skin_take_word(stream,&id) || id!=expected || !skin_take_word(stream,&count) ||
            !count || count>candidate->skeleton.count || (version==1U && count>4U))
        {r=HENKA_ERROR_ASSET_SOURCE;break;}
        skin_weight_block* w=NULL;
        r=skin_block_allocate(candidate,count,&w);
        if (r!=HENKA_SUCCESS) break;
        candidate->weights[i]=w;
        for (size_t j=0U;j<w->count;++j)
        {
            if (!skin_take_word(stream,&w->values[j].bone) || !skin_take_weight(stream,&w->values[j].weight))
            {r=HENKA_ERROR_ASSET_SOURCE;break;}
        }
        if (r==HENKA_SUCCESS && !skin_canonical_weights(w,candidate->skeleton.count))
            r=HENKA_ERROR_ASSET_SOURCE;
    }
    return r;
}

henka_result henka_skin_binding_write_weights(const henka_skin_binding* binding,henka_settings* settings)
{
    if (!binding || !settings || !skin_asset_platform()) return HENKA_ERROR_INVALID_ARGUMENT;
    if (henka_skin_binding_weight_edit_active(binding)) return HENKA_ERROR_INVALID_STATE;
    skin_weight_stream stream={0};
    stream.output=settings;
    henka_result r=skin_write_rows(&stream,binding);
    if (r==HENKA_SUCCESS) (void)skin_flush_chunk(&stream);
    return stream.status==HENKA_SUCCESS ? r : stream.status;
}

henka_result henka_skin_binding_read_weights(const henka_settings* settings,
    const henka_authoring_mesh* rest,const henka_skeleton* rig,henka_skin_binding** out)
{
    if (!settings || !rest || !rig || !rig->count || !out || *out || !skin_asset_platform())
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skin_binding* candidate=henka_calloc(1,sizeof(*candidate));
    if (!candidate) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result r=henka_skeleton_clone(rig,&candidate->skeleton);
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_clone(rest,&candidate->rest);
    skin_weight_stream stream={0};
    stream.input=settings;
    if (r==HENKA_SUCCESS) r=skin_read_rows(&stream,candidate,2U);
    if (r==HENKA_SUCCESS && (!stream.cursor || *stream.cursor)) r=HENKA_ERROR_ASSET_SOURCE;
    if (r==HENKA_SUCCESS)
    {
        char key[64];
        (void)snprintf(key,sizeof(key),"skin.words.%zu",stream.index);
        if (henka_settings_has_key(settings,key)) r=HENKA_ERROR_ASSET_SOURCE;
    }
    if (r!=HENKA_SUCCESS) {henka_skin_binding_destroy(candidate);return r;}
    skin_spatial_initialize(candidate);
    *out=candidate;
    return HENKA_SUCCESS;
}

static henka_result skin_write_asset(FILE* f,const void* context)
{
    const henka_skin_binding* binding=context;
    uint32_t version=1U;
    /* Keep v1 interoperability when representable; v2 expands the count. */
    for (size_t i=0U;i<binding->capacity;++i)
        if (binding->weights[i] && binding->weights[i]->count>4U) {version=2U;break;}
    if (fwrite("HSKN",1U,4U,f)!=4U || !skin_write_word(f,version) ||
        !skin_write_rig(f,&binding->skeleton)) return HENKA_ERROR_ASSET_SOURCE;
    henka_result r=henka_authoring_mesh_write_stream(binding->rest,f);
    if (r!=HENKA_SUCCESS) return r;
    skin_weight_stream stream={0};
    stream.file=f;
    return skin_write_rows(&stream,binding);
}

henka_result henka_skin_binding_save_file(const henka_skin_binding* binding,const char* path)
{
    if (!binding || !skin_asset_platform() || !henka_skeleton_validate(&binding->skeleton) ||
        !binding->skeleton.count || !henka_authoring_mesh_validate(binding->rest))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (binding->edit_active) return HENKA_ERROR_INVALID_STATE;
    return henka_persistence_write_atomic_stream(path,skin_write_asset,binding);
}

static henka_result skin_read_asset(FILE* f,henka_skin_binding** out)
{
    char magic[4];
    uint32_t version;
    henka_skeleton rig={0};
    if (fread(magic,1U,4U,f)!=4U || memcmp(magic,"HSKN",4U)!=0 ||
        !skin_read_word(f,&version) || (version!=1U && version!=2U))
        return HENKA_ERROR_ASSET_SOURCE;
    henka_result r=skin_read_rig(f,&rig);
    if (r!=HENKA_SUCCESS) return r;
    henka_skin_binding* candidate=henka_calloc(1U,sizeof(*candidate));
    if (!candidate) {henka_skeleton_destroy(&rig);return HENKA_ERROR_OUT_OF_MEMORY;}
    candidate->skeleton=rig;
    rig=(henka_skeleton){0};
    r=henka_authoring_mesh_read_stream_new(f,false,&candidate->rest);
    skin_weight_stream stream={0};
    stream.file=f;
    if (r==HENKA_SUCCESS) r=skin_read_rows(&stream,candidate,version);
    if (r==HENKA_SUCCESS && (fgetc(f)!=EOF || ferror(f))) r=HENKA_ERROR_ASSET_SOURCE;
    if (r!=HENKA_SUCCESS) {henka_skin_binding_destroy(candidate);return r;}
    skin_spatial_initialize(candidate);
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

#include <henka/authoring_morph.h>
#include <henka/memory.h>

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct morph_target_entry
{
    henka_authoring_morph_id id;
    char* name;
    float minimum;
    float maximum;
    henka_authoring_morph_delta* deltas;
    size_t count;
} morph_target_entry;

struct henka_authoring_morph_set
{
    henka_authoring_mesh* rest;
    morph_target_entry* targets;
    size_t count;
    size_t capacity;
};

typedef struct morph_weight
{
    float value;
    bool present;
} morph_weight;

typedef struct morph_contribution
{
    henka_authoring_vertex_id vertex;
    henka_authoring_morph_id target;
    double xyz[3];
} morph_contribution;

static bool finite_vec3(henka_vec3 value)
{
    return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

static bool usable_name(const char* name)
{
    if (name == NULL || *name == '\0') return false;
    for (const unsigned char* p=(const unsigned char*)name;*p!='\0';++p)
        if (*p<32U || *p==127U) return false;
    return true;
}

static size_t target_lower_bound(const henka_authoring_morph_set* set,
    henka_authoring_morph_id id)
{
    size_t lo=0U,hi=set->count;
    while (lo<hi)
    {
        const size_t mid=lo+(hi-lo)/2U;
        if (set->targets[mid].id<id) lo=mid+1U;
        else hi=mid;
    }
    return lo;
}

static int compare_delta(const void* left,const void* right)
{
    const henka_authoring_morph_delta* a=left;
    const henka_authoring_morph_delta* b=right;
    if (a->vertex_id<b->vertex_id) return -1;
    return a->vertex_id>b->vertex_id ? 1 : 0;
}

static int compare_contribution(const void* left,const void* right)
{
    const morph_contribution* a=left;
    const morph_contribution* b=right;
    if (a->vertex<b->vertex) return -1;
    if (a->vertex>b->vertex) return 1;
    if (a->target<b->target) return -1;
    return a->target>b->target ? 1 : 0;
}

static henka_result geometry_validate(const henka_authoring_mesh* mesh)
{
    if (!henka_authoring_mesh_validate(mesh)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (henka_authoring_mesh_get_counts(mesh).faces==0U) return HENKA_SUCCESS;
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    for (size_t i=0U;i<desc.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        henka_vec3 normal;
        const henka_result normal_result=henka_authoring_mesh_get_face_normal(mesh,id,&normal);
        if (normal_result!=HENKA_SUCCESS) return normal_result;
    }
    henka_authoring_triangle_geometry geometry={0};
    const henka_result result=henka_authoring_mesh_export_triangle_geometry(mesh,&geometry);
    henka_authoring_triangle_geometry_destroy(&geometry);
    return result;
}

henka_result henka_authoring_morph_set_create(
    const henka_authoring_mesh* rest,henka_authoring_morph_set** out)
{
    if (out==NULL || *out!=NULL || rest==NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=geometry_validate(rest);
    if (result!=HENKA_SUCCESS) return result;
    henka_authoring_morph_set* set=henka_calloc(1U,sizeof(*set));
    if (set==NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    result=henka_authoring_mesh_clone(rest,&set->rest);
    if (result!=HENKA_SUCCESS)
    {
        henka_free(set);
        return result;
    }
    *out=set;
    return HENKA_SUCCESS;
}

void henka_authoring_morph_set_destroy(henka_authoring_morph_set* set)
{
    if (set==NULL) return;
    for (size_t i=0U;i<set->count;++i)
    {
        henka_free(set->targets[i].name);
        henka_free(set->targets[i].deltas);
    }
    henka_free(set->targets);
    henka_authoring_mesh_destroy(set->rest);
    henka_free(set);
}

const henka_authoring_mesh* henka_authoring_morph_set_get_rest(
    const henka_authoring_morph_set* set)
{
    return set!=NULL ? set->rest : NULL;
}

size_t henka_authoring_morph_set_get_target_count(
    const henka_authoring_morph_set* set)
{
    return set!=NULL ? set->count : 0U;
}

henka_result henka_authoring_morph_set_get_target_at(
    const henka_authoring_morph_set* set,size_t index,
    henka_authoring_morph_target* out)
{
    if (set==NULL || out==NULL || index>=set->count) return HENKA_ERROR_INVALID_ARGUMENT;
    const morph_target_entry* entry=&set->targets[index];
    *out=(henka_authoring_morph_target){entry->id,entry->name,
        entry->minimum,entry->maximum,entry->deltas,entry->count};
    return HENKA_SUCCESS;
}

henka_result henka_authoring_morph_set_add_target(
    henka_authoring_morph_set* set,const henka_authoring_morph_target* target)
{
    if (set==NULL || target==NULL || target->id==0U ||
        !usable_name(target->name) || !isfinite(target->minimum) ||
        !isfinite(target->maximum) || target->minimum>0.0f ||
        target->maximum<0.0f || target->minimum==target->maximum ||
        target->delta_count==0U || target->deltas==NULL ||
        target->delta_count>henka_authoring_mesh_get_counts(set->rest).vertices ||
        target->delta_count>SIZE_MAX/sizeof(*target->deltas))
        return HENKA_ERROR_INVALID_ARGUMENT;

    const size_t index=target_lower_bound(set,target->id);
    if (index<set->count && set->targets[index].id==target->id)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<set->count;++i)
        if (strcmp(set->targets[i].name,target->name)==0)
            return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<target->delta_count;++i)
        if (!finite_vec3(target->deltas[i].offset) ||
            henka_authoring_mesh_get_vertex(set->rest,target->deltas[i].vertex_id)==NULL)
            return HENKA_ERROR_INVALID_ARGUMENT;

    morph_target_entry entry={target->id,NULL,target->minimum,target->maximum,NULL,target->delta_count};
    const size_t length=strlen(target->name);
    if (length==SIZE_MAX) return HENKA_ERROR_NUMERIC_RANGE;
    entry.name=henka_malloc(length+1U);
    entry.deltas=henka_malloc(entry.count*sizeof(*entry.deltas));
    if (entry.name==NULL || entry.deltas==NULL)
    {
        henka_free(entry.name);henka_free(entry.deltas);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memcpy(entry.name,target->name,length+1U);
    memcpy(entry.deltas,target->deltas,entry.count*sizeof(*entry.deltas));
    qsort(entry.deltas,entry.count,sizeof(*entry.deltas),compare_delta);
    for (size_t i=1U;i<entry.count;++i)
        if (entry.deltas[i-1U].vertex_id==entry.deltas[i].vertex_id)
        {
            henka_free(entry.name);henka_free(entry.deltas);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }

    if (set->count==set->capacity)
    {
        const size_t max=SIZE_MAX/sizeof(*set->targets);
        if (set->capacity>=max)
        {
            henka_free(entry.name);henka_free(entry.deltas);
            return HENKA_ERROR_NUMERIC_RANGE;
        }
        size_t capacity=set->capacity==0U ? 1U :
            (set->capacity>max/2U ? max : set->capacity*2U);
        morph_target_entry* resized=henka_realloc(set->targets,capacity*sizeof(*resized));
        if (resized==NULL)
        {
            henka_free(entry.name);henka_free(entry.deltas);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        set->targets=resized;
        set->capacity=capacity;
    }
    if (index<set->count)
        memmove(set->targets+index+1U,set->targets+index,
            (set->count-index)*sizeof(*set->targets));
    set->targets[index]=entry;
    ++set->count;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_morph_set_evaluate(
    const henka_authoring_morph_set* set,
    const henka_authoring_morph_selection* selections,size_t selection_count,
    henka_authoring_mesh** out)
{
    if (set==NULL || out==NULL || *out!=NULL ||
        selection_count>set->count || (selection_count>0U && selections==NULL))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (selection_count==0U) return henka_authoring_mesh_clone(set->rest,out);

    morph_weight* weights=henka_calloc(set->count,sizeof(*weights));
    if (weights==NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result result=HENKA_SUCCESS;
    morph_contribution* entries=NULL;
    henka_authoring_mesh* candidate=NULL;
    size_t count=0U;
    for (size_t i=0U;i<selection_count;++i)
    {
        const size_t index=target_lower_bound(set,selections[i].id);
        if (index==set->count || set->targets[index].id!=selections[i].id ||
            weights[index].present || !isfinite(selections[i].value) ||
            selections[i].value<set->targets[index].minimum ||
            selections[i].value>set->targets[index].maximum)
        {
            result=HENKA_ERROR_INVALID_ARGUMENT;
            goto done;
        }
        weights[index]=(morph_weight){selections[i].value,true};
        if (weights[index].value!=0.0f)
        {
            if (set->targets[index].count>SIZE_MAX-count)
            {
                result=HENKA_ERROR_NUMERIC_RANGE;
                goto done;
            }
            count+=set->targets[index].count;
        }
    }
    if (count==0U)
    {
        result=henka_authoring_mesh_clone(set->rest,&candidate);
        goto done;
    }
    if (count>SIZE_MAX/sizeof(*entries))
    {
        result=HENKA_ERROR_NUMERIC_RANGE;
        goto done;
    }
    entries=henka_malloc(count*sizeof(*entries));
    if (entries==NULL)
    {
        result=HENKA_ERROR_OUT_OF_MEMORY;
        goto done;
    }
    size_t at=0U;
    for (size_t i=0U;i<set->count;++i)
    {
        const double weight=(double)weights[i].value;
        if (weight==0.0) continue;
        const morph_target_entry* target=&set->targets[i];
        for (size_t j=0U;j<target->count;++j)
        {
            const henka_authoring_morph_delta* delta=&target->deltas[j];
            entries[at++]=(morph_contribution){delta->vertex_id,target->id,
                {weight*delta->offset.x,weight*delta->offset.y,weight*delta->offset.z}};
        }
    }
    qsort(entries,count,sizeof(*entries),compare_contribution);
    result=henka_authoring_mesh_clone(set->rest,&candidate);
    if (result!=HENKA_SUCCESS) goto done;
    for (size_t i=0U;i<count;)
    {
        const henka_authoring_vertex_id vertex=entries[i].vertex;
        const henka_authoring_vertex* source=henka_authoring_mesh_get_vertex(set->rest,vertex);
        if (source==NULL)
        {
            result=HENKA_ERROR_INVALID_STATE;
            goto done;
        }
        double position[3]={source->position.x,source->position.y,source->position.z};
        do
        {
            for (size_t j=0U;j<3U;++j) position[j]+=entries[i].xyz[j];
            ++i;
        } while (i<count && entries[i].vertex==vertex);
        for (size_t j=0U;j<3U;++j)
            if (!isfinite(position[j]) || fabs(position[j])>FLT_MAX)
            {
                result=HENKA_ERROR_NUMERIC_RANGE;
                goto done;
            }
        result=henka_authoring_mesh_set_vertex_position(candidate,vertex,
            (henka_vec3){(float)position[0],(float)position[1],(float)position[2]});
        if (result!=HENKA_SUCCESS) goto done;
    }
    result=geometry_validate(candidate);

done:
    henka_free(entries);
    henka_free(weights);
    if (result!=HENKA_SUCCESS) henka_authoring_mesh_destroy(candidate);
    else *out=candidate;
    return result;
}

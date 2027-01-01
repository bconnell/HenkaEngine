#ifndef HENKA_LOCAL_LIGHT_COLLECTION_H
#define HENKA_LOCAL_LIGHT_COLLECTION_H
#include <henka/scene.h>
#include <henka/memory.h>
#include <string.h>
/* Stable indices 0..3 remain the inline authoritative first chunk. Only
 * active entries beyond that chunk occupy this sorted sparse extension.
 * The allocator and representable index domain, not a policy count, bound
 * memory. A removed slot is reused just like the original API. */
typedef struct henka_local_light_extension {
    henka_scene_light_entry* entries;
    size_t count;
    size_t capacity;
} henka_local_light_extension;
henka_result henka_scene_validate_light(henka_scene_light_desc* light);
static inline size_t henka_local_light_find(const henka_local_light_extension* e,uint32_t id)
{
    size_t lo=0,hi=e->count;
    while(lo<hi){size_t mid=lo+(hi-lo)/2; if(e->entries[mid].index<id)lo=mid+1;else hi=mid;}
    return lo;
}
static inline uint32_t henka_local_light_next(const henka_local_light_extension* e)
{
    uint32_t next=HENKA_SCENE_MAX_LOCAL_LIGHTS;
    for(size_t i=0;i<e->count&&e->entries[i].index==next;++i){if(next==UINT32_MAX-1U)return UINT32_MAX;++next;}
    return next;
}
static inline henka_result henka_local_light_validate_extension(const henka_scene_light_entry* entries,size_t count)
{
    if(count && !entries)return HENKA_ERROR_INVALID_ARGUMENT;
    if(count>SIZE_MAX/sizeof(*entries) || count>UINT32_MAX-HENKA_SCENE_MAX_LOCAL_LIGHTS)return HENKA_ERROR_LIMIT;
    for(size_t i=0;i<count;++i){
        henka_scene_light_desc d=entries[i].light;
        if(entries[i].index<HENKA_SCENE_MAX_LOCAL_LIGHTS || entries[i].index==UINT32_MAX ||
            (i && entries[i-1].index>=entries[i].index) || henka_scene_validate_light(&d)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}
static inline bool henka_local_light_desc_equal(const henka_scene_light_desc* a,const henka_scene_light_desc* b)
{
    return a->type==b->type&&a->position.x==b->position.x&&a->position.y==b->position.y&&a->position.z==b->position.z&&
        a->direction.x==b->direction.x&&a->direction.y==b->direction.y&&a->direction.z==b->direction.z&&
        a->color.x==b->color.x&&a->color.y==b->color.y&&a->color.z==b->color.z&&a->intensity==b->intensity&&
        a->range==b->range&&a->inner_cone_cosine==b->inner_cone_cosine&&a->outer_cone_cosine==b->outer_cone_cosine&&a->enabled==b->enabled&&
        a->upper_cutoff.enabled==b->upper_cutoff.enabled&&
        a->upper_cutoff.up.x==b->upper_cutoff.up.x&&a->upper_cutoff.up.y==b->upper_cutoff.up.y&&
        a->upper_cutoff.up.z==b->upper_cutoff.up.z&&
        a->upper_cutoff.fade_start_radians==b->upper_cutoff.fade_start_radians&&
        a->upper_cutoff.fade_end_radians==b->upper_cutoff.fade_end_radians;
}
static inline bool henka_local_light_extension_equal(const henka_local_light_extension* e,
    const henka_scene_light_entry* entries,size_t count)
{
    if(e->count!=count || (count&&!entries))return false;
    for(size_t i=0;i<count;++i)
        if(e->entries[i].index!=entries[i].index || !henka_local_light_desc_equal(&e->entries[i].light,&entries[i].light))return false;
    return true;
}
static inline henka_result henka_local_light_copy(henka_local_light_extension* target,const henka_local_light_extension* source)
{
    henka_scene_light_entry* candidate=NULL;
    if(source->count){
        if(source->count>SIZE_MAX/sizeof(*candidate))return HENKA_ERROR_LIMIT;
        candidate=henka_malloc(source->count*sizeof(*candidate));if(!candidate)return HENKA_ERROR_OUT_OF_MEMORY;
        memcpy(candidate,source->entries,source->count*sizeof(*candidate));
    }
    henka_free(target->entries);target->entries=candidate;target->count=source->count;target->capacity=source->count;return HENKA_SUCCESS;
}
static inline henka_result henka_local_light_replace(henka_local_light_extension* e,const henka_scene_light_entry* entries,size_t count)
{
    henka_result r=henka_local_light_validate_extension(entries,count);
    if(r!=HENKA_SUCCESS)return r;
    if(henka_local_light_extension_equal(e,entries,count))return HENKA_SUCCESS;
    henka_scene_light_entry* copy=NULL;
    if(count){
        copy=henka_malloc(count*sizeof(*copy));
        if(!copy)return HENKA_ERROR_OUT_OF_MEMORY;
        memcpy(copy,entries,count*sizeof(*copy));
        for(size_t i=0;i<count;++i)(void)henka_scene_validate_light(&copy[i].light);
    }
    henka_free(e->entries);e->entries=copy;e->count=count;e->capacity=count;return HENKA_SUCCESS;
}
static inline henka_result henka_local_light_insert(henka_local_light_extension* e,uint32_t id,henka_scene_light_desc d)
{
    if(id<HENKA_SCENE_MAX_LOCAL_LIGHTS || id==UINT32_MAX || henka_scene_validate_light(&d)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
    size_t at=henka_local_light_find(e,id);
    if(at<e->count&&e->entries[at].index==id)return HENKA_ERROR_INVALID_ARGUMENT;
    if(e->count==e->capacity){
        size_t maximum=SIZE_MAX/sizeof(*e->entries);
        if(maximum>UINT32_MAX-HENKA_SCENE_MAX_LOCAL_LIGHTS)maximum=UINT32_MAX-HENKA_SCENE_MAX_LOCAL_LIGHTS;
        if(e->count>=maximum)return HENKA_ERROR_LIMIT;
        size_t next=e->capacity?e->capacity:4U;
        if(next<e->count+1U)next=next>maximum/2U?maximum:next*2U;
        if(next>maximum)next=maximum;
        henka_scene_light_entry* candidate=henka_realloc(e->entries,next*sizeof(*candidate));
        if(!candidate)return HENKA_ERROR_OUT_OF_MEMORY;
        e->entries=candidate;e->capacity=next;
    }
    memmove(e->entries+at+1U,e->entries+at,(e->count-at)*sizeof(*e->entries));
    e->entries[at]=(henka_scene_light_entry){id,d};++e->count;return HENKA_SUCCESS;
}
static inline henka_result henka_local_light_get(const henka_local_light_extension* e,uint32_t id,henka_scene_light_desc* out)
{
    size_t at=henka_local_light_find(e,id);
    if(!out||at==e->count||e->entries[at].index!=id)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=e->entries[at].light;return HENKA_SUCCESS;
}
static inline henka_result henka_local_light_update(henka_local_light_extension* e,uint32_t id,henka_scene_light_desc d)
{
    size_t at=henka_local_light_find(e,id);
    if(at==e->count||e->entries[at].index!=id||henka_scene_validate_light(&d)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
    e->entries[at].light=d;return HENKA_SUCCESS;
}
static inline henka_result henka_local_light_remove(henka_local_light_extension* e,uint32_t id)
{
    size_t at=henka_local_light_find(e,id);
    if(at==e->count||e->entries[at].index!=id)return HENKA_ERROR_INVALID_ARGUMENT;
    memmove(e->entries+at,e->entries+at+1U,(e->count-at-1U)*sizeof(*e->entries));
    --e->count;
    if(!e->count){henka_free(e->entries);e->entries=NULL;e->capacity=0;}
    return HENKA_SUCCESS;
}
#endif

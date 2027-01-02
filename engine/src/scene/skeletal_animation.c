#include <henka/skeletal_animation.h>
#include "skeletal_animation_internal.h"
#include <henka/memory.h>
#include "../core/checked.h"

#include <math.h>
#include <string.h>

struct henka_skeletal_clip
{
    henka_skeleton skeleton;
    uint32_t duration;
    size_t count;
    size_t capacity;
    henka_skeletal_key* keys;
    size_t contact_count,contact_capacity;
    henka_skeletal_contact* contacts;
};

static bool skeletal_transform_equal(henka_transform a,henka_transform b)
{
    return a.position.x==b.position.x && a.position.y==b.position.y &&
        a.position.z==b.position.z && a.rotation.x==b.rotation.x &&
        a.rotation.y==b.rotation.y && a.rotation.z==b.rotation.z &&
        a.rotation.w==b.rotation.w && a.scale.x==b.scale.x &&
        a.scale.y==b.scale.y && a.scale.z==b.scale.z;
}

static bool skeletal_valid_rigs_match(const henka_skeleton* a,const henka_skeleton* b)
{
    if (a->count!=b->count) return false;
    for (size_t i=0U;i<a->count;++i)
    {
        const henka_skeleton_bone* x=&a->bones[i];
        const henka_skeleton_bone* y=&b->bones[i];
        if (x->parent!=y->parent || x->length!=y->length ||
            strcmp(x->name,y->name)!=0 || !skeletal_transform_equal(x->rest,y->rest)) return false;
    }
    return true;
}

bool henka_skeletal_rigs_match(const henka_skeleton* a,const henka_skeleton* b)
{
    return henka_skeleton_validate(a) && henka_skeleton_validate(b) &&
        skeletal_valid_rigs_match(a,b);
}

/* Clip owners already validated and cloned their immutable rest rigs. */
bool henka_skeletal_clips_match_owned(const henka_skeletal_clip* a,const henka_skeletal_clip* b)
{
    return a && b && (a==b || skeletal_valid_rigs_match(&a->skeleton,&b->skeleton));
}

henka_result henka_skeletal_clip_create(const henka_skeleton* skeleton,uint32_t duration,
    henka_skeletal_clip** out)
{
    if (out) *out=NULL;
    if (!out || !duration || !henka_skeleton_validate(skeleton) || !skeleton->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton_palette palette={0};
    henka_result r=henka_skeleton_evaluate(skeleton,NULL,&palette);
    henka_skeleton_palette_destroy(&palette);
    if (r!=HENKA_SUCCESS) return r;
    henka_skeletal_clip* clip=henka_calloc(1U,sizeof(*clip));
    if (!clip) return HENKA_ERROR_OUT_OF_MEMORY;
    r=henka_skeleton_clone(skeleton,&clip->skeleton);
    if (r!=HENKA_SUCCESS) {henka_skeletal_clip_destroy(clip);return r;}
    clip->duration=duration;
    *out=clip;
    return HENKA_SUCCESS;
}

void henka_skeletal_clip_destroy(henka_skeletal_clip* clip)
{
    if (!clip) return;
    henka_free(clip->contacts);
    henka_free(clip->keys);
    henka_skeleton_destroy(&clip->skeleton);
    henka_free(clip);
}

const henka_skeleton* henka_skeletal_clip_get_skeleton(const henka_skeletal_clip* clip)
{return clip?&clip->skeleton:NULL;}

uint32_t henka_skeletal_clip_get_duration(const henka_skeletal_clip* clip)
{return clip?clip->duration:0U;}

size_t henka_skeletal_clip_get_key_count(const henka_skeletal_clip* clip)
{return clip?clip->count:0U;}

henka_result henka_skeletal_clip_get_key(const henka_skeletal_clip* clip,size_t index,
    henka_skeletal_key* out)
{
    if (!clip || !out || index>=clip->count) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=clip->keys[index];
    return HENKA_SUCCESS;
}

static size_t skeletal_lower_bound(const henka_skeletal_clip* clip,uint32_t bone,uint32_t tick)
{
    size_t lo=0U,hi=clip->count;
    while (lo<hi)
    {
        const size_t mid=lo+(hi-lo)/2U;
        const henka_skeletal_key* k=&clip->keys[mid];
        if (k->bone<bone || (k->bone==bone && k->tick<tick)) lo=mid+1U;
        else hi=mid;
    }
    return lo;
}

henka_result henka_skeletal_clip_get_track_range(const henka_skeletal_clip* clip,
    uint32_t bone,size_t* first,size_t* end)
{
    if (!clip || bone>=clip->skeleton.count || !first || !end || first==end)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *first=skeletal_lower_bound(clip,bone,0U);
    *end=skeletal_lower_bound(clip,bone+1U,0U);
    return HENKA_SUCCESS;
}

henka_result henka_skeletal_clip_lower_bound(const henka_skeletal_clip* clip,
    uint32_t bone,uint32_t tick,size_t* index)
{
    if (!clip || bone>=clip->skeleton.count || !index)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *index=skeletal_lower_bound(clip,bone,tick);
    return HENKA_SUCCESS;
}

static bool skeletal_key_at(const henka_skeletal_clip* clip,size_t at,uint32_t bone,uint32_t tick)
{
    return at<clip->count && clip->keys[at].bone==bone && clip->keys[at].tick==tick;
}

static bool skeletal_key_valid(const henka_skeletal_clip* clip,const henka_skeletal_key* key)
{
    return clip && key && key->bone<clip->skeleton.count && key->tick<=clip->duration &&
        (key->interpolation==HENKA_SKELETAL_STEP || key->interpolation==HENKA_SKELETAL_LINEAR) &&
        henka_skeleton_transform_valid(key->local);
}

henka_result henka_skeletal_clip_set_duration(henka_skeletal_clip* clip,uint32_t duration)
{
    if (!clip || !duration) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<clip->count;++i)
        if (clip->keys[i].tick>duration) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0U;i<clip->contact_count;++i)
        if (clip->contacts[i].end>duration) return HENKA_ERROR_INVALID_STATE;
    clip->duration=duration;
    return HENKA_SUCCESS;
}

size_t henka_skeletal_clip_get_contact_count(const henka_skeletal_clip* clip)
{return clip?clip->contact_count:0U;}

henka_result henka_skeletal_clip_get_contact(const henka_skeletal_clip* clip,
    size_t index,henka_skeletal_contact* out)
{
    if (!clip || !out || index>=clip->contact_count) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=clip->contacts[index];
    return HENKA_SUCCESS;
}

static size_t contact_lower_bound(const henka_skeletal_clip* clip,uint32_t effector,uint32_t start)
{
    size_t lo=0,hi=clip->contact_count;
    while (lo<hi)
    {
        const size_t mid=lo+(hi-lo)/2U;
        const henka_skeletal_contact* c=&clip->contacts[mid];
        if (c->effector<effector || (c->effector==effector && c->start<start)) lo=mid+1U;
        else hi=mid;
    }
    return lo;
}

henka_result henka_skeletal_clip_add_contact(henka_skeletal_clip* clip,
    const henka_skeletal_contact* contact)
{
    if (!clip || !contact || contact->root>=clip->skeleton.count ||
        contact->effector>=clip->skeleton.count || contact->root==contact->effector ||
        contact->start>=contact->end || contact->end>clip->duration ||
        !isfinite(contact->sole.x) || !isfinite(contact->sole.y) || !isfinite(contact->sole.z) ||
        !isfinite(contact->weight) || contact->weight<=0.0f || contact->weight>1.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    uint32_t ancestor=clip->skeleton.bones[contact->effector].parent;
    while (ancestor!=HENKA_SKELETON_NO_PARENT && ancestor!=contact->root)
        ancestor=clip->skeleton.bones[ancestor].parent;
    if (ancestor!=contact->root) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_skeletal_contact c=*contact;
    const size_t at=contact_lower_bound(clip,c.effector,c.start);
    if ((at && clip->contacts[at-1U].effector==c.effector && clip->contacts[at-1U].end>c.start) ||
        (at<clip->contact_count && clip->contacts[at].effector==c.effector && c.end>clip->contacts[at].start))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (clip->contact_count==clip->contact_capacity)
    {
        size_t required,capacity,bytes;
        if (!henka_checked_size_add(clip->contact_count,1U,&required) ||
            !henka_checked_capacity(clip->contact_capacity,required,8U,
                SIZE_MAX/sizeof(*clip->contacts),&capacity) ||
            !henka_checked_size_multiply(capacity,sizeof(*clip->contacts),&bytes))
            return HENKA_ERROR_LIMIT;
        henka_skeletal_contact* next=henka_realloc(clip->contacts,bytes);
        if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
        clip->contacts=next;
        clip->contact_capacity=capacity;
    }
    memmove(clip->contacts+at+1U,clip->contacts+at,(clip->contact_count-at)*sizeof(*clip->contacts));
    clip->contacts[at]=c;
    ++clip->contact_count;
    return HENKA_SUCCESS;
}

henka_result henka_skeletal_clip_remove_contact(henka_skeletal_clip* clip,
    uint32_t effector,uint32_t start)
{
    if (!clip) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t at=contact_lower_bound(clip,effector,start);
    if (at==clip->contact_count || clip->contacts[at].effector!=effector || clip->contacts[at].start!=start)
        return HENKA_ERROR_INVALID_ARGUMENT;
    memmove(clip->contacts+at,clip->contacts+at+1U,(clip->contact_count-at-1U)*sizeof(*clip->contacts));
    --clip->contact_count;
    return HENKA_SUCCESS;
}

henka_result henka_skeletal_clip_set_key(henka_skeletal_clip* clip,const henka_skeletal_key* key)
{
    if (!skeletal_key_valid(clip,key)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_skeletal_key candidate=*key;
    const size_t at=skeletal_lower_bound(clip,candidate.bone,candidate.tick);
    if (skeletal_key_at(clip,at,candidate.bone,candidate.tick))
    {
        clip->keys[at]=candidate;
        return HENKA_SUCCESS;
    }
    if (clip->count==clip->capacity)
    {
        size_t required,capacity,bytes;
        if (!henka_checked_size_add(clip->count,1U,&required) ||
            !henka_checked_capacity(clip->capacity,required,16U,
                SIZE_MAX/sizeof(*clip->keys),&capacity) ||
            !henka_checked_size_multiply(capacity,sizeof(*clip->keys),&bytes))
            return HENKA_ERROR_LIMIT;
        henka_skeletal_key* next=henka_realloc(clip->keys,bytes);
        if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
        clip->keys=next;
        clip->capacity=capacity;
    }
    memmove(clip->keys+at+1U,clip->keys+at,(clip->count-at)*sizeof(*clip->keys));
    clip->keys[at]=candidate;
    ++clip->count;
    return HENKA_SUCCESS;
}

henka_result henka_skeletal_clip_remove_key(henka_skeletal_clip* clip,uint32_t bone,uint32_t tick)
{
    if (!clip) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t at=skeletal_lower_bound(clip,bone,tick);
    if (!skeletal_key_at(clip,at,bone,tick)) return HENKA_ERROR_INVALID_ARGUMENT;
    memmove(clip->keys+at,clip->keys+at+1U,(clip->count-at-1U)*sizeof(*clip->keys));
    --clip->count;
    return HENKA_SUCCESS;
}

henka_result henka_skeletal_clip_move_key(henka_skeletal_clip* clip,uint32_t bone,uint32_t from,uint32_t to)
{
    if (!clip || to>clip->duration) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t src=skeletal_lower_bound(clip,bone,from);
    if (!skeletal_key_at(clip,src,bone,from)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (from==to) return HENKA_SUCCESS;
    size_t dst=skeletal_lower_bound(clip,bone,to);
    if (skeletal_key_at(clip,dst,bone,to)) return HENKA_ERROR_INVALID_STATE;
    henka_skeletal_key candidate=clip->keys[src];
    candidate.tick=to;
    if (dst>src)
    {
        --dst;
        memmove(clip->keys+src,clip->keys+src+1U,(dst-src)*sizeof(*clip->keys));
    }
    else
        memmove(clip->keys+dst+1U,clip->keys+dst,(src-dst)*sizeof(*clip->keys));
    clip->keys[dst]=candidate;
    return HENKA_SUCCESS;
}

static henka_quat skeletal_slerp(henka_quat a,henka_quat b,double remaining,double t)
{
    a=henka_quat_normalize(a);
    b=henka_quat_normalize(b);
    double dot=(double)a.x*b.x+(double)a.y*b.y+(double)a.z*b.z+(double)a.w*b.w;
    if (dot<0.0)
    {
        b=(henka_quat){-b.x,-b.y,-b.z,-b.w};
        dot=-dot;
    }
    double x=remaining,y=t;
    if (dot<0.9995)
    {
        const double theta=acos(fmin(1.0,dot));
        const double inv=1.0/sin(theta);
        x=sin(remaining*theta)*inv;
        y=sin(t*theta)*inv;
    }
    return henka_quat_normalize((henka_quat){
        (float)(x*a.x+y*b.x),(float)(x*a.y+y*b.y),
        (float)(x*a.z+y*b.z),(float)(x*a.w+y*b.w)});
}

static henka_transform skeletal_mix_weights(henka_transform a,henka_transform b,double x,double t)
{
    if (t<=0.0) return a;
    if (x<=0.0) return b;
    return (henka_transform){
        {(float)(x*a.position.x+t*b.position.x),
         (float)(x*a.position.y+t*b.position.y),
         (float)(x*a.position.z+t*b.position.z)},
        skeletal_slerp(a.rotation,b.rotation,x,t),{1.0f,1.0f,1.0f}};
}

static henka_transform skeletal_mix(henka_transform a,henka_transform b,double t)
{
    return skeletal_mix_weights(a,b,1.0-t,t);
}

static bool skeletal_local_tick(const henka_skeletal_clip* clip,uint64_t tick,
    henka_skeletal_playback playback,uint32_t* out)
{
    if (!clip || !clip->duration || (playback!=HENKA_SKELETAL_CLAMP &&
        playback!=HENKA_SKELETAL_LOOP && playback!=HENKA_SKELETAL_PING_PONG))
        return false;
    const uint64_t duration=clip->duration;
    uint64_t local=tick;
    if (playback==HENKA_SKELETAL_CLAMP) {if (local>duration) local=duration;}
    else if (playback==HENKA_SKELETAL_LOOP) local%=duration;
    else
    {
        const uint64_t period=2U*duration;
        local%=period;
        if (local>duration) local=period-local;
    }
    *out=(uint32_t)local;
    return true;
}

/* The two sorted-track cursors skip whole keyed intervals by binary search.
 * Unkeyed joints never search the key table. */
static henka_transform skeletal_sample_joint(const henka_skeletal_clip* clip,
    uint32_t bone,uint32_t tick,double fraction,size_t* cursor)
{
    const size_t start=*cursor;
    if (start==clip->count || clip->keys[start].bone!=bone)
        return clip->skeleton.bones[bone].rest;
    const size_t end=skeletal_lower_bound(clip,bone+1U,0U);
    size_t right=skeletal_lower_bound(clip,bone,tick);
    /* Keep the fractional part separate even near UINT32_MAX. */
    if (fraction>0.0 && right<end && clip->keys[right].tick==tick) ++right;
    *cursor=end;
    if (right==start) return clip->keys[start].local;
    if (right==end) return clip->keys[end-1U].local;
    if (clip->keys[right].tick==tick) return clip->keys[right].local;
    const henka_skeletal_key* a=&clip->keys[right-1U];
    const henka_skeletal_key* b=&clip->keys[right];
    return a->interpolation==HENKA_SKELETAL_STEP?a->local:
        skeletal_mix(a->local,b->local,((double)(tick-a->tick)+fraction)/(double)(b->tick-a->tick));
}

static henka_result skeletal_sample_owned(const henka_skeletal_clip* a,uint32_t tick_a,
    const henka_skeletal_clip* b,uint32_t tick_b,double fraction_a,double fraction_b,
    double remaining,double weight,henka_skeleton_pose* out)
{
    /* All inputs have been checked and the clips own validated immutable
     * rigs and keys. There is no fallible operation after the output
     * allocation preflight, so equal-sized storage can be reused safely. */
    const size_t count=a->skeleton.count;
    henka_transform* local=out->count==count?out->local:NULL;
    if (!local)
    {
        size_t bytes;
        if (!henka_checked_size_multiply(count,sizeof(*local),&bytes))
            return HENKA_ERROR_LIMIT;
        local=henka_malloc(bytes);
        if (!local) return HENKA_ERROR_OUT_OF_MEMORY;
    }
    size_t cursor_a=0U,cursor_b=0U;
    for (size_t i=0U;i<count;++i)
    {
        const henka_transform first=skeletal_sample_joint(a,(uint32_t)i,tick_a,fraction_a,&cursor_a);
        if (b)
        {
            const henka_transform second=skeletal_sample_joint(b,(uint32_t)i,tick_b,fraction_b,&cursor_b);
            local[i]=skeletal_mix_weights(first,second,remaining,weight);
        }
        else local[i]=first;
    }
    if (local!=out->local)
    {
        henka_skeleton_pose_destroy(out);
        out->local=local;
        out->count=count;
    }
    return HENKA_SUCCESS;
}

henka_result henka_skeletal_clip_sample(const henka_skeletal_clip* clip,uint64_t tick,
    henka_skeletal_playback playback,henka_skeleton_pose* out)
{
    uint32_t local;
    if (!out || !skeletal_local_tick(clip,tick,playback,&local))
        return HENKA_ERROR_INVALID_ARGUMENT;
    return skeletal_sample_owned(clip,local,NULL,0U,0.0,0.0,1.0,0.0,out);
}

henka_result henka_skeletal_sample_pair_owned(const henka_skeletal_clip* a,uint64_t tick_a,
    henka_skeletal_playback mode_a,const henka_skeletal_clip* b,uint64_t tick_b,
    henka_skeletal_playback mode_b,double fraction_a,double fraction_b,
    uint64_t elapsed,uint64_t duration,henka_skeleton_pose* out)
{
    uint32_t local_a,local_b;
    if (!out || !isfinite(fraction_a) || fraction_a<0.0 || fraction_a>=1.0 ||
        !isfinite(fraction_b) || fraction_b<0.0 || fraction_b>=1.0 ||
        (fraction_a!=0.0 && mode_a!=HENKA_SKELETAL_LOOP) ||
        (fraction_b!=0.0 && (!b || mode_b!=HENKA_SKELETAL_LOOP)) ||
        !skeletal_local_tick(a,tick_a,mode_a,&local_a)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!b) return skeletal_sample_owned(a,local_a,NULL,0U,fraction_a,0.0,1.0,0.0,out);
    if (!duration || elapsed>duration || !skeletal_local_tick(b,tick_b,mode_b,&local_b) ||
        !henka_skeletal_clips_match_owned(a,b)) return HENKA_ERROR_INVALID_ARGUMENT;
    /* Subtract in ticks before either fraction rounds to one. */
    return skeletal_sample_owned(a,local_a,b,local_b,fraction_a,fraction_b,
        (double)(duration-elapsed)/(double)duration,(double)elapsed/(double)duration,out);
}

henka_result henka_skeletal_pose_blend(const henka_skeleton* skeleton,
    const henka_skeleton_pose* a,const henka_skeleton_pose* b,float weight,
    const float* mask,size_t mask_count,henka_skeleton_pose* out)
{
    if (!out || !henka_skeleton_pose_validate(skeleton,a) ||
        !henka_skeleton_pose_validate(skeleton,b) || !isfinite(weight) ||
        weight<0.0f || weight>1.0f || (mask?mask_count!=skeleton->count:mask_count!=0U))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;mask && i<a->count;++i)
        if (!isfinite(mask[i]) || mask[i]<0.0f || mask[i]>1.0f)
            return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton_pose candidate={0};
    const henka_result r=henka_skeleton_pose_clone(a,&candidate);
    if (r!=HENKA_SUCCESS) return r;
    for (size_t i=0U;i<a->count;++i)
    {
        const double t=mask?(double)weight*mask[i]:weight;
        candidate.local[i]=skeletal_mix(a->local[i],b->local[i],t);
    }
    henka_skeleton_pose_destroy(out);
    *out=candidate;
    return HENKA_SUCCESS;
}

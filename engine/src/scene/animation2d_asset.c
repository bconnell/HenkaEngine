#include <henka/animation2d_asset.h>
#include <string.h>

#define HEADER 20U
#define STATE 16U
#define FRAME 12U
#define RULE 40U

static uint64_t get(const unsigned char* p,unsigned int n)
{
    uint64_t v=0U;
    for (unsigned int i=0U;i<n;++i) v|=(uint64_t)p[i]<<(8U*i);
    return v;
}
static void put(unsigned char* p,uint64_t v,unsigned int n)
{
    for (unsigned int i=0U;i<n;++i) p[i]=(unsigned char)(v>>(8U*i));
}
static uint32_t checksum(const unsigned char* p,size_t n)
{
    uint32_t crc=UINT32_MAX;
    for (size_t i=0U;i<n;++i)
    {
        crc^=p[i];
        for (unsigned int j=0U;j<8U;++j)
            crc=(crc>>1U)^((crc&1U)?UINT32_C(0xedb88320):0U);
    }
    return ~crc;
}
static bool overlap(const void* a,size_t n,const void* b,size_t m)
{
    const uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n && m && (x<=y ? y-x<n : x-y<m);
}
static size_t wire_size(henka_animation2d_asset_counts c)
{
    return HEADER+c.states*STATE+c.frames*FRAME+c.transitions*RULE+4U;
}
static const unsigned char* find_state(const unsigned char* p,size_t n,uint64_t id)
{
    size_t lo=0U,hi=n;
    while (lo<hi)
    {
        const size_t mid=lo+(hi-lo)/2U;
        if (get(p+mid*STATE,8U)<id) lo=mid+1U; else hi=mid;
    }
    return lo<n && get(p+lo*STATE,8U)==id ? p+lo*STATE : NULL;
}
henka_result henka_animation2d_asset_inspect(const void* bytes,size_t size,henka_animation2d_asset_counts* out)
{
    const unsigned char* p=bytes;
    if (!p || !out || overlap(p,size,out,sizeof(*out))) return HENKA_ERROR_INVALID_ARGUMENT;
    if (size<HEADER+STATE+FRAME+4U || size>HENKA_ANIMATION2D_ASSET_MAX_BYTES ||
        memcmp(p,"HAG2",4U) || get(p+4U,4U)!=HENKA_ANIMATION2D_ASSET_VERSION)
        return HENKA_ERROR_ASSET_SOURCE;
    const henka_animation2d_asset_counts c={(size_t)get(p+8U,4U),(size_t)get(p+12U,4U),(size_t)get(p+16U,4U)};
    if (!c.states || c.states>HENKA_ANIMATION2D_MAX_STATES || !c.frames ||
        c.frames>HENKA_ANIMATION2D_MAX_TOTAL_FRAMES || c.transitions>HENKA_ANIMATION2D_MAX_TRANSITIONS ||
        size!=wire_size(c) || get(p+size-4U,4U)!=checksum(p,size-4U)) return HENKA_ERROR_ASSET_SOURCE;
    const unsigned char* states=p+HEADER;
    const unsigned char* frames=states+c.states*STATE;
    const unsigned char* rules=frames+c.frames*FRAME;
    uint64_t previous=0U;
    size_t total=0U;
    for (size_t i=0U;i<c.states;++i)
    {
        const unsigned char* s=states+i*STATE;
        const uint64_t id=get(s,8U), count=get(s+8U,4U);
        if (id<=previous || !count || count>HENKA_SPRITE2D_MAX_FRAMES || count>c.frames-total ||
            get(s+12U,4U)>HENKA_SPRITE2D_PING_PONG) return HENKA_ERROR_ASSET_SOURCE;
        previous=id; total+=(size_t)count;
    }
    if (total!=c.frames) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<c.frames;++i)
        if (!get(frames+i*FRAME,8U) || !get(frames+i*FRAME+8U,4U)) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<c.transitions;++i)
    {
        const unsigned char* r=rules+i*RULE;
        const uint64_t from=get(r,8U),to=get(r+8U,8U),finished=get(r+36U,4U);
        const unsigned char* s=find_state(states,c.states,from);
        if (!s || from==to || !find_state(states,c.states,to) || (get(r+24U,4U)&get(r+28U,4U)) ||
            finished>1U || (finished && get(s+12U,4U)!=HENKA_SPRITE2D_ONCE)) return HENKA_ERROR_ASSET_SOURCE;
    }
    *out=c; return HENKA_SUCCESS;
}
henka_result henka_animation2d_asset_decode(const void* bytes,size_t size,
    const henka_animation2d_asset_storage* storage,henka_animation2d_graph* out)
{
    henka_animation2d_asset_counts c;
    if (!storage || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_animation2d_asset_inspect(bytes,size,&c);
    if (result!=HENKA_SUCCESS) return result;
    if (storage->capacity.states<c.states || storage->capacity.frames<c.frames ||
        storage->capacity.transitions<c.transitions) return HENKA_ERROR_LIMIT;
    if (!storage->states || !storage->frames || (c.transitions && !storage->transitions)) return HENKA_ERROR_INVALID_ARGUMENT;
    const void* addresses[]={bytes,storage,out,storage->states,storage->frames,storage->transitions};
    const size_t sizes[]={size,sizeof(*storage),sizeof(*out),c.states*sizeof(*storage->states),
        c.frames*sizeof(*storage->frames),c.transitions*sizeof(*storage->transitions)};
    for (size_t i=0U;i<6U;++i)
        for (size_t j=i+1U;j<6U;++j)
            if (overlap(addresses[i],sizes[i],addresses[j],sizes[j])) return HENKA_ERROR_INVALID_ARGUMENT;
    const unsigned char* s=(const unsigned char*)bytes+HEADER;
    const unsigned char* f=s+c.states*STATE;
    const unsigned char* r=f+c.frames*FRAME;
    size_t at=0U;
    for (size_t i=0U;i<c.states;++i,s+=STATE)
    {
        const size_t count=(size_t)get(s+8U,4U);
        storage->states[i]=(henka_animation2d_state_def){get(s,8U),storage->frames+at,count,(henka_sprite2d_playback)get(s+12U,4U)};
        at+=count;
    }
    for (size_t i=0U;i<c.frames;++i,f+=FRAME)
        storage->frames[i]=(henka_sprite2d_frame){get(f,8U),(uint32_t)get(f+8U,4U)};
    for (size_t i=0U;i<c.transitions;++i,r+=RULE)
    {
        const uint32_t bits=(uint32_t)get(r+32U,4U);
        const int32_t priority=bits<=INT32_MAX ? (int32_t)bits : -1-(int32_t)(UINT32_MAX-bits);
        storage->transitions[i]=(henka_animation2d_transition){get(r,8U),get(r+8U,8U),get(r+16U,8U),
            (uint32_t)get(r+24U,4U),(uint32_t)get(r+28U,4U),priority,get(r+36U,4U)!=0U};
    }
    *out=(henka_animation2d_graph){storage->states,c.states,storage->transitions,c.transitions};
    return HENKA_SUCCESS;
}
henka_result henka_animation2d_asset_encode(const henka_animation2d_graph* graph,
    void* bytes,size_t capacity,size_t* required)
{
    henka_animation2d_state state;
    henka_sprite2d_sample sample;
    if (!graph || !graph->states || !graph->state_count || !required || (!bytes && capacity) ||
        henka_animation2d_start(graph,graph->states[0].id,&state,&sample)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_animation2d_asset_counts c={graph->state_count,0U,graph->transition_count};
    for (size_t i=0U;i<c.states;++i) c.frames+=graph->states[i].frame_count;
    const size_t size=wire_size(c), touched=capacity<size ? capacity : size;
    const void* addresses[]={graph,graph->states,graph->transitions};
    const size_t sizes[]={sizeof(*graph),c.states*sizeof(*graph->states),c.transitions*sizeof(*graph->transitions)};
    if (overlap(bytes,touched,required,sizeof(*required))) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<3U;++i)
        if (overlap(addresses[i],sizes[i],required,sizeof(*required)) || overlap(addresses[i],sizes[i],bytes,touched))
            return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<c.states;++i)
    {
        const henka_animation2d_state_def* s=&graph->states[i];
        const size_t n=s->frame_count*sizeof(*s->frames);
        if (overlap(s->frames,n,required,sizeof(*required)) || overlap(s->frames,n,bytes,touched))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *required=size;
    if (!bytes) return HENKA_SUCCESS;
    if (capacity<size) return HENKA_ERROR_LIMIT;
    unsigned char* p=bytes;
    memcpy(p,"HAG2",4U); put(p+4U,HENKA_ANIMATION2D_ASSET_VERSION,4U);
    put(p+8U,c.states,4U); put(p+12U,c.frames,4U); put(p+16U,c.transitions,4U);
    unsigned char* s=p+HEADER;
    unsigned char* f=s+c.states*STATE;
    unsigned char* r=f+c.frames*FRAME;
    for (size_t i=0U;i<c.states;++i,s+=STATE)
    {
        const henka_animation2d_state_def* def=&graph->states[i];
        put(s,def->id,8U); put(s+8U,def->frame_count,4U); put(s+12U,(uint32_t)def->playback,4U);
        for (size_t j=0U;j<def->frame_count;++j,f+=FRAME)
        { put(f,def->frames[j].region_id,8U); put(f+8U,def->frames[j].duration_ticks,4U); }
    }
    for (size_t i=0U;i<c.transitions;++i,r+=RULE)
    {
        const henka_animation2d_transition* rule=&graph->transitions[i];
        put(r,rule->from_id,8U); put(r+8U,rule->to_id,8U); put(r+16U,rule->minimum_ticks,8U);
        put(r+24U,rule->required_flags,4U); put(r+28U,rule->forbidden_flags,4U);
        put(r+32U,(uint32_t)rule->priority,4U); put(r+36U,rule->require_finished?1U:0U,4U);
    }
    put(p+size-4U,checksum(p,size-4U),4U);
    return HENKA_SUCCESS;
}

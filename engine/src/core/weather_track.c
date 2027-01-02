#include <henka/weather_track.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

_Static_assert(CHAR_BIT==8 && sizeof(float)==4 && FLT_RADIX==2 &&
    FLT_MANT_DIG==24 && FLT_MAX_EXP==128,"HWTK requires IEEE binary32");
#define HWTK_MAGIC UINT32_C(0x4b545748)
#define HWTK_HEADER 24U
#define HWTK_KEY 108U

/* Compare spans without end-address addition or unrelated pointer ordering.
 * Callers still own the validity and lifetime of their supplied storage. */
static bool spans_overlap(const void* a,size_t a_size,const void* b,size_t b_size)
{
    const uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    if (!a_size || !b_size) return false;
    return x<=y ? y-x<a_size : x-y<b_size;
}

static bool weather_track_header_valid(const henka_weather_track* t)
{
    return t && t->ticks_per_second && t->ticks_per_second<=1000000U &&
        t->count>0U && t->count<=HENKA_SCENE_MAX_WEATHER_KEYS;
}

henka_result henka_weather_track_validate(const henka_weather_track* t)
{
    henka_scene_weather_state sample;
    if (!weather_track_header_valid(t)) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_scene_weather_sample(t->keys,t->count,t->loop_period,0U,&sample);
}
henka_result henka_weather_track_edit(henka_weather_track* t,henka_weather_track* scratch,
    const henka_weather_edit* edits,size_t count)
{
    if (!scratch || !t || count>2U*HENKA_SCENE_MAX_WEATHER_KEYS ||
        (count && !edits) ||
        spans_overlap(t,sizeof(*t),scratch,sizeof(*scratch)) ||
        spans_overlap(scratch,sizeof(*scratch),edits,count*sizeof(*edits)) ||
        henka_weather_track_validate(t)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<count;++i)
        if ((i && edits[i-1U].tick>=edits[i].tick) ||
            (!edits[i].erase && edits[i].key.tick!=edits[i].tick))
            return HENKA_ERROR_INVALID_ARGUMENT;
    if (!count) return HENKA_SUCCESS;
    *scratch=*t;
    for (unsigned int pass=0U;pass<2U;++pass)
        for (size_t i=0U;i<count;++i)
        {
            size_t j=0U;
            bool present;
            if (edits[i].erase!=(pass==0U)) continue;
            while (j<scratch->count && scratch->keys[j].tick<edits[i].tick) ++j;
            present=j<scratch->count && scratch->keys[j].tick==edits[i].tick;
            if (edits[i].erase)
            {
                if (!present) return HENKA_ERROR_INVALID_STATE;
                if (j+1U<scratch->count)
                    memmove(&scratch->keys[j],&scratch->keys[j+1U],
                        (scratch->count-j-1U)*sizeof(scratch->keys[0]));
                --scratch->count;
                scratch->keys[scratch->count]=(henka_scene_weather_key){0};
            }
            else
            {
                if (!present)
                {
                    if (scratch->count==HENKA_SCENE_MAX_WEATHER_KEYS) return HENKA_ERROR_LIMIT;
                    if (j<scratch->count)
                        memmove(&scratch->keys[j+1U],&scratch->keys[j],
                            (scratch->count-j)*sizeof(scratch->keys[0]));
                    ++scratch->count;
                }
                scratch->keys[j]=edits[i].key;
            }
        }
    if (henka_weather_track_validate(scratch)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    *t=*scratch; return HENKA_SUCCESS;
}
henka_result henka_weather_player_seek(henka_scene* scene,const henka_weather_track* t,
    henka_weather_player* player,uint64_t tick)
{
    henka_result r;
    /* Only read indexed timeline state after bounded header admission.
     * The canonical scene sampler validates every key and the loop before
     * publication; a separate tick-zero sample would repeat that scan. */
    if (!player || !weather_track_header_valid(t)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (t->loop_period) tick%=t->loop_period;
    else if (tick>t->keys[t->count-1U].tick) tick=t->keys[t->count-1U].tick;
    r=henka_scene_apply_weather_track(scene,t->keys,t->count,t->loop_period,tick);
    if (r==HENKA_SUCCESS) player->tick=tick;
    return r;
}
henka_result henka_weather_player_advance(henka_scene* scene,const henka_weather_track* t,
    henka_weather_player* player,uint64_t delta)
{
    uint64_t tick,last;
    if (!player || !weather_track_header_valid(t)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (t->loop_period)
    {
        uint64_t a=player->tick%t->loop_period,b=delta%t->loop_period;
        /* Modular addition without wrapping at UINT64_MAX. */
        tick=b>=t->loop_period-a ? b-(t->loop_period-a) : a+b;
    }
    else
    {
        last=t->keys[t->count-1U].tick;
        tick=player->tick>=last || delta>=last-player->tick ? last : player->tick+delta;
    }
    return henka_weather_player_seek(scene,t,player,tick);
}
typedef struct wire {
    const unsigned char* in;
    unsigned char* out;
    size_t length,at;
} wire;
static bool u32(wire* w,uint32_t* value)
{
    if (w->at>w->length || w->length-w->at<4U) return false;
    if (w->in)
    {
        const unsigned char* p=w->in+w->at;
        *value=(uint32_t)p[0]|((uint32_t)p[1]<<8U)|((uint32_t)p[2]<<16U)|((uint32_t)p[3]<<24U);
    }
    else if (w->out)
        for (unsigned int i=0U;i<4U;++i) w->out[w->at+i]=(unsigned char)(*value>>(8U*i));
    w->at+=4U; return true;
}
static bool u64(wire* w,uint64_t* value)
{
    uint32_t a=0U,b=0U;
    if (!w->in) { a=(uint32_t)*value; b=(uint32_t)(*value>>32U); }
    if (!u32(w,&a) || !u32(w,&b)) return false;
    if (w->in) *value=(uint64_t)a|((uint64_t)b<<32U);
    return true;
}
static bool f32(wire* w,float* value)
{
    uint32_t bits=0U;
    if (!w->in) memcpy(&bits,value,4U);
    if (!u32(w,&bits)) return false;
    if (w->in) memcpy(value,&bits,4U);
    return isfinite(*value);
}
static bool vec2(wire* w,henka_vec2* v) { return f32(w,&v->x) && f32(w,&v->y); }
static bool vec3(wire* w,henka_vec3* v) { return f32(w,&v->x) && f32(w,&v->y) && f32(w,&v->z); }
static bool key(wire* w,henka_scene_weather_key* k)
{
    uint32_t curve=0U,enabled=0U;
    henka_scene_cloud_desc* c=&k->state.clouds;
    henka_scene_precipitation_desc* p=&k->state.precipitation;
    if (!w->in) { curve=(uint32_t)k->curve; enabled=c->enabled ? 1U : 0U; }
    if (!u64(w,&k->tick) || !u32(w,&curve) || curve>(uint32_t)HENKA_SCENE_WEATHER_SMOOTH ||
        !u32(w,&enabled) || enabled>1U) return false;
    if (w->in) { k->curve=(henka_scene_weather_curve)curve; c->enabled=enabled!=0U; }
    return f32(w,&c->coverage) && f32(w,&c->density) && f32(w,&c->base_height) &&
        f32(w,&c->thickness) && f32(w,&c->horizontal_scale) && vec2(w,&c->wind) &&
        vec2(w,&c->offset) && f32(w,&c->shadow_strength) &&
        f32(w,&k->state.aerial_perspective_density) &&
        f32(w,&p->rain) && f32(w,&p->snow) && vec2(w,&p->wind) &&
        vec3(w,&p->rain_offset) && vec3(w,&p->snow_offset) &&
        f32(w,&p->storm_strength) && f32(w,&p->storm_phase);
}
static bool header(wire* w,uint32_t* rate,uint32_t* count,uint64_t* period)
{
    uint32_t magic=HWTK_MAGIC,version=HENKA_WEATHER_TRACK_VERSION;
    return u32(w,&magic) && u32(w,&version) && magic==HWTK_MAGIC &&
        version==HENKA_WEATHER_TRACK_VERSION && u32(w,rate) && u32(w,count) &&
        u64(w,period) && w->at==HWTK_HEADER;
}
static uint32_t crc32(const unsigned char* bytes,size_t size)
{
    uint32_t crc=UINT32_MAX;
    for (size_t i=0U;i<size;++i)
    {
        crc^=bytes[i];
        for (unsigned int bit=0U;bit<8U;++bit)
            crc=(crc>>1U)^((crc&1U) ? UINT32_C(0xedb88320) : 0U);
    }
    return ~crc;
}
static bool write_track(wire* w,const henka_weather_track* t)
{
    uint32_t rate=t->ticks_per_second,count=(uint32_t)t->count;
    uint64_t period=t->loop_period;
    if (!header(w,&rate,&count,&period)) return false;
    for (size_t i=0U;i<t->count;++i)
    {
        henka_scene_weather_key k=t->keys[i];
        if (!key(w,&k)) return false;
    }
    return w->at==w->length;
}
henka_result henka_weather_track_encode(const henka_weather_track* t,void* bytes,size_t capacity,size_t* required)
{
    wire w={0};
    size_t size;
    uint32_t crc;
    if (!required || !t || (!bytes && capacity) ||
        spans_overlap(required,sizeof(*required),t,sizeof(*t)) ||
        henka_weather_track_validate(t)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    size=HWTK_HEADER+t->count*HWTK_KEY+4U;
    const size_t touched=capacity<size ? capacity : size;
    if (bytes && (spans_overlap(bytes,touched,t,sizeof(*t)) ||
        spans_overlap(bytes,touched,required,sizeof(*required))))
        return HENKA_ERROR_INVALID_ARGUMENT;
    w.length=size-4U;
    if (!write_track(&w,t)) return HENKA_ERROR_INVALID_ARGUMENT;
    *required=size;
    if (!bytes) return HENKA_SUCCESS;
    if (capacity<size) return HENKA_ERROR_LIMIT;
    w.at=0U; w.out=bytes;
    if (!write_track(&w,t)) return HENKA_ERROR_INVALID_ARGUMENT;
    crc=crc32(w.out,w.at); w.length=size;
    return u32(&w,&crc) ? HENKA_SUCCESS : HENKA_ERROR_LIMIT;
}
henka_result henka_weather_track_decode(const void* bytes,size_t size,henka_weather_track* t,
    henka_weather_track* scratch)
{
    wire w={0};
    uint32_t count=0U,rate=0U,crc=0U;
    uint64_t period=0U;
    if (!bytes || !t || !scratch ||
        spans_overlap(t,sizeof(*t),scratch,sizeof(*scratch)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (size<HWTK_HEADER+HWTK_KEY+4U || size>HENKA_WEATHER_TRACK_MAX_BYTES)
        return HENKA_ERROR_ASSET_SOURCE;
    if (spans_overlap(bytes,size,t,sizeof(*t)) ||
        spans_overlap(bytes,size,scratch,sizeof(*scratch)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    w.in=bytes; w.length=size; w.at=size-4U;
    if (!u32(&w,&crc) || crc!=crc32(w.in,size-4U)) return HENKA_ERROR_ASSET_SOURCE;
    w.at=0U; w.length=size-4U;
    if (!header(&w,&rate,&count,&period) || !count || count>HENKA_SCENE_MAX_WEATHER_KEYS ||
        size!=HWTK_HEADER+(size_t)count*HWTK_KEY+4U) return HENKA_ERROR_ASSET_SOURCE;
    memset(scratch,0,sizeof(*scratch));
    scratch->count=count; scratch->ticks_per_second=rate; scratch->loop_period=period;
    for (size_t i=0U;i<count;++i)
        if (!key(&w,&scratch->keys[i])) return HENKA_ERROR_ASSET_SOURCE;
    if (w.at!=w.length || henka_weather_track_validate(scratch)!=HENKA_SUCCESS)
        return HENKA_ERROR_ASSET_SOURCE;
    *t=*scratch; return HENKA_SUCCESS;
}
static FILE* open_file(const char* path,const char* mode)
{
#if defined(_WIN32)
    FILE* file=NULL;
    if (fopen_s(&file,path,mode)!=0) return NULL;
    return file;
#else
    return fopen(path,mode);
#endif
}
henka_result henka_weather_track_save(const henka_weather_track* t,const char* root,
    const char* relative,void* bytes,size_t capacity)
{
    static const char suffix[]=".hwtk-tmp";
    char *path=NULL,*temporary=NULL,*relative_temp=NULL;
    FILE* file=NULL;
    size_t size,length;
    bool owns=false;
    henka_result r;
    if (!root || !relative || !*relative || !bytes || !capacity) return HENKA_ERROR_INVALID_ARGUMENT;
    r=henka_weather_track_encode(t,bytes,capacity,&size);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_path_resolve_confined(root,relative,&path);
    if (r!=HENKA_SUCCESS) goto cleanup;
    length=strlen(relative);
    if (length>SIZE_MAX-sizeof(suffix)) { r=HENKA_ERROR_LIMIT; goto cleanup; }
    relative_temp=henka_malloc(length+sizeof(suffix));
    if (!relative_temp) { r=HENKA_ERROR_OUT_OF_MEMORY; goto cleanup; }
    memcpy(relative_temp,relative,length); memcpy(relative_temp+length,suffix,sizeof(suffix));
    r=henka_path_resolve_confined(root,relative_temp,&temporary);
    if (r!=HENKA_SUCCESS) goto cleanup;
    r=henka_path_ensure_parent_directory(path);
    if (r!=HENKA_SUCCESS) goto cleanup;
    file=open_file(temporary,"wbx");
    if (!file) { r=HENKA_ERROR_PLATFORM; goto cleanup; }
    owns=true;
    if (fwrite(bytes,1U,size,file)!=size || fflush(file)!=0) { r=HENKA_ERROR_PLATFORM; goto cleanup; }
    if (fclose(file)!=0) { file=NULL; r=HENKA_ERROR_PLATFORM; goto cleanup; }
    file=NULL;
    r=henka_file_atomic_replace(temporary,path);
    if (r==HENKA_SUCCESS) owns=false;
cleanup:
    if (file) (void)fclose(file);
    if (owns) (void)remove(temporary);
    henka_free(relative_temp); henka_free(temporary); henka_free(path);
    return r;
}
henka_result henka_weather_track_load(const char* root,const char* relative,void* bytes,
    size_t capacity,henka_weather_track* t,henka_weather_track* scratch)
{
    char* path=NULL;
    FILE* file;
    size_t size,limit;
    int extra;
    henka_result r;
    if (!root || !relative || !*relative || !bytes || !capacity || !t || !scratch)
        return HENKA_ERROR_INVALID_ARGUMENT;
    limit=capacity<HENKA_WEATHER_TRACK_MAX_BYTES ? capacity : HENKA_WEATHER_TRACK_MAX_BYTES;
    if (spans_overlap(t,sizeof(*t),scratch,sizeof(*scratch)) ||
        spans_overlap(bytes,limit,t,sizeof(*t)) ||
        spans_overlap(bytes,limit,scratch,sizeof(*scratch)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    r=henka_path_resolve_confined(root,relative,&path);
    if (r!=HENKA_SUCCESS) { henka_free(path); return r; }
    file=open_file(path,"rb"); henka_free(path);
    if (!file) return HENKA_ERROR_PLATFORM;
    size=fread(bytes,1U,limit,file); extra=fgetc(file);
    r=ferror(file) ? HENKA_ERROR_PLATFORM : extra!=EOF ? HENKA_ERROR_LIMIT : HENKA_SUCCESS;
    if (fclose(file)!=0) r=HENKA_ERROR_PLATFORM;
    if (r!=HENKA_SUCCESS) return r;
    return henka_weather_track_decode(bytes,size,t,scratch);
}

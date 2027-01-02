#include <henka/skeletal_clip_asset.h>
#include <henka/skeleton_asset.h>
#include "skeleton_asset_stream.h"
#include "../core/persistence_stream.h"

#include <float.h>
#include <stdio.h>
#include <string.h>

/* Preserve the original small-file writer choice for older readers.
 * This is a codec selection threshold, not a reader or product limit. */
#define CLIP_LEGACY_WRITE_COMPAT_KEYS 2048U
#define CLIP_WORDS 10U
#define CLIP_RECORD_BYTES (CLIP_WORDS*8U+1U)

static bool clip_platform(void)
{
    return sizeof(float)==sizeof(uint32_t) && FLT_RADIX==2 && FLT_MANT_DIG==24 && FLT_MAX_EXP==128;
}

static void clip_hex(char* out,uint32_t value)
{
    const char digits[]="0123456789abcdef";
    for (size_t i=0U;i<8U;++i) out[i]=digits[(value>>((7U-i)*4U))&15U];
}

static bool clip_unhex(const char* text,uint32_t* out)
{
    uint32_t value=0U;
    for (size_t i=0U;i<8U;++i)
    {
        const char c=text[i];
        uint32_t n;
        if (c>='0' && c<='9') n=(uint32_t)(c-'0');
        else if (c>='a' && c<='f') n=(uint32_t)(c-'a'+10);
        else return false;
        value=(value<<4U)|n;
    }
    *out=value;
    return true;
}

static uint32_t clip_bits(float value)
{
    uint32_t bits=0U;
    memcpy(&bits,&value,sizeof(bits));
    return bits;
}

static float clip_float(uint32_t bits)
{
    float value=0.0f;
    memcpy(&value,&bits,sizeof(bits));
    return value;
}

static henka_result clip_put_word(henka_settings* s,const char* key,uint32_t value)
{
    char text[9];
    clip_hex(text,value);text[8]='\0';
    return henka_settings_set_string(s,key,text);
}

static bool clip_get_word(const henka_settings* s,const char* key,uint32_t* value)
{
    const char* text=henka_settings_get_string(s,key,NULL);
    return text && strlen(text)==8U && clip_unhex(text,value);
}

static bool clip_key_name(char* text,size_t capacity,size_t index)
{
    const int n=snprintf(text,capacity,"clip.key.%zu",index);
    return n>0 && (size_t)n<capacity;
}

static void clip_pack(const henka_skeletal_key* key,char text[CLIP_RECORD_BYTES])
{
    const henka_transform t=key->local;
    const uint32_t words[CLIP_WORDS]={key->bone,key->tick,(uint32_t)key->interpolation,
        clip_bits(t.position.x),clip_bits(t.position.y),clip_bits(t.position.z),
        clip_bits(t.rotation.x),clip_bits(t.rotation.y),clip_bits(t.rotation.z),clip_bits(t.rotation.w)};
    for (size_t i=0U;i<CLIP_WORDS;++i) clip_hex(text+8U*i,words[i]);
    text[CLIP_RECORD_BYTES-1U]='\0';
}

static bool clip_unpack(const char* text,henka_skeletal_key* key)
{
    if (!text || strlen(text)!=CLIP_RECORD_BYTES-1U) return false;
    uint32_t w[CLIP_WORDS];
    for (size_t i=0U;i<CLIP_WORDS;++i)
        if (!clip_unhex(text+8U*i,&w[i])) return false;
    if (w[2]>(uint32_t)HENKA_SKELETAL_LINEAR) return false;
    key->bone=w[0];key->tick=w[1];
    key->interpolation=(henka_skeletal_interpolation)w[2];
    key->local=henka_transform_identity();
    key->local.position=(henka_vec3){clip_float(w[3]),clip_float(w[4]),clip_float(w[5])};
    key->local.rotation=(henka_quat){clip_float(w[6]),clip_float(w[7]),clip_float(w[8]),clip_float(w[9])};
    return henka_skeleton_transform_valid(key->local);
}

/* Fixed-width binary32 contact fields; exact rig and clip clock are
 * already owned by the containing clip. */
#define CONTACT_BYTES 64U
static void contact_pack(const henka_skeletal_contact* c,char text[CONTACT_BYTES+1U])
{
    const uint32_t w[]={c->root,c->effector,c->start,c->end,
        clip_bits(c->sole.x),clip_bits(c->sole.y),clip_bits(c->sole.z),clip_bits(c->weight)};
    for (size_t i=0;i<8U;++i) clip_hex(text+i*8U,w[i]);
    text[CONTACT_BYTES]=0;
}
static bool contact_unpack(const char* text,henka_skeletal_contact* c)
{
    if (!text || strlen(text)!=CONTACT_BYTES) return false;
    uint32_t w[8]={0};
    for (size_t i=0;i<8U;++i) if (!clip_unhex(text+i*8U,&w[i])) return false;
    *c=(henka_skeletal_contact){w[0],w[1],w[2],w[3],
        {clip_float(w[4]),clip_float(w[5]),clip_float(w[6])},clip_float(w[7])};
    return true;
}
static henka_result contact_read(henka_skeletal_clip* clip,const char* text,
    henka_skeletal_contact* previous,bool have_previous)
{
    henka_skeletal_contact c;
    if (!contact_unpack(text,&c) ||
        (have_previous && (c.effector<previous->effector ||
         (c.effector==previous->effector && c.start<previous->end))))
        return HENKA_ERROR_ASSET_SOURCE;
    henka_result r=henka_skeletal_clip_add_contact(clip,&c);
    if (r==HENKA_ERROR_INVALID_ARGUMENT) r=HENKA_ERROR_ASSET_SOURCE;
    if (r==HENKA_SUCCESS) *previous=c;
    return r;
}
/* HCL2 streams large clips without materializing a settings map.
 * Key fields reuse the exact v1 codec. */
static henka_result clip_write_stream(FILE* file,const void* context)
{
    const henka_skeletal_clip* clip=context;
    const uint64_t count=(uint64_t)henka_skeletal_clip_get_key_count(clip);
    char header[28];
    const uint64_t contacts=(uint64_t)henka_skeletal_clip_get_contact_count(clip);
    memcpy(header,contacts?"HCL3":"HCL2",4U);
    clip_hex(header+4U,henka_skeletal_clip_get_duration(clip));
    clip_hex(header+12U,(uint32_t)(count>>32U));
    clip_hex(header+20U,(uint32_t)count);
    if (fwrite(header,1U,sizeof(header),file)!=sizeof(header)) return HENKA_ERROR_ASSET_SOURCE;
    henka_result result=henka_skeleton_write_asset_stream(henka_skeletal_clip_get_skeleton(clip),file);
    for (size_t i=0U;i<(size_t)count && result==HENKA_SUCCESS;++i)
    {
        henka_skeletal_key key;
        char record[CLIP_RECORD_BYTES];
        result=henka_skeletal_clip_get_key(clip,i,&key);
        if (result!=HENKA_SUCCESS) break;
        clip_pack(&key,record);
        if (fwrite(record,1U,sizeof(record)-1U,file)!=sizeof(record)-1U)
            result=HENKA_ERROR_ASSET_SOURCE;
    }
    if (result==HENKA_SUCCESS && contacts)
    {
        char total[16];clip_hex(total,(uint32_t)(contacts>>32U));clip_hex(total+8U,(uint32_t)contacts);
        if (fwrite(total,1U,sizeof(total),file)!=sizeof(total)) result=HENKA_ERROR_ASSET_SOURCE;
        for (size_t i=0;i<(size_t)contacts && result==HENKA_SUCCESS;++i)
        {
            henka_skeletal_contact c;char record[CONTACT_BYTES+1U];
            result=henka_skeletal_clip_get_contact(clip,i,&c);
            if (result!=HENKA_SUCCESS) break;
            contact_pack(&c,record);
            if (fwrite(record,1U,CONTACT_BYTES,file)!=CONTACT_BYTES) result=HENKA_ERROR_ASSET_SOURCE;
        }
    }
    return result;
}

static henka_result clip_read_stream(FILE* file,bool has_contacts,henka_skeletal_clip** out)
{
    /* Magic has been consumed. Reject unrepresentable counts, but do not
     * allocate from an untrusted count before receiving actual key records. */
    char header[24];
    uint32_t duration,high,low;
    if (fread(header,1U,sizeof(header),file)!=sizeof(header) ||
        !clip_unhex(header,&duration) || !duration ||
        !clip_unhex(header+8U,&high) || !clip_unhex(header+16U,&low))
        return HENKA_ERROR_ASSET_SOURCE;
    const uint64_t count=((uint64_t)high<<32U)|low;
    if (count>SIZE_MAX/sizeof(henka_skeletal_key)) return HENKA_ERROR_LIMIT;
    henka_skeleton rig={0};
    henka_result result=henka_skeleton_read_asset_stream(file,&rig);
    henka_skeletal_clip* candidate=NULL;
    if (result==HENKA_SUCCESS) result=henka_skeletal_clip_create(&rig,duration,&candidate);
    uint32_t last_bone=0U,last_tick=0U;
    for (size_t i=0U;i<(size_t)count && result==HENKA_SUCCESS;++i)
    {
        char record[CLIP_RECORD_BYTES];
        henka_skeletal_key key;
        if (fread(record,1U,sizeof(record)-1U,file)!=sizeof(record)-1U)
        {
            result=HENKA_ERROR_ASSET_SOURCE;
            break;
        }
        record[sizeof(record)-1U]='\0';
        if (!clip_unpack(record,&key) || key.bone>=rig.count || key.tick>duration ||
            (i && (key.bone<last_bone || (key.bone==last_bone && key.tick<=last_tick))))
        {
            result=HENKA_ERROR_ASSET_SOURCE;
            break;
        }
        result=henka_skeletal_clip_set_key(candidate,&key);
        last_bone=key.bone;
        last_tick=key.tick;
    }
    if (result==HENKA_SUCCESS && has_contacts)
    {
        char total[16]; uint32_t ch=0,cl=0;
        if (fread(total,1U,sizeof(total),file)!=sizeof(total) ||
            !clip_unhex(total,&ch) || !clip_unhex(total+8U,&cl))
            result=HENKA_ERROR_ASSET_SOURCE;
        const uint64_t contacts=((uint64_t)ch<<32U)|cl;
        if (!contacts) result=HENKA_ERROR_ASSET_SOURCE;
        if (contacts>SIZE_MAX/sizeof(henka_skeletal_contact)) result=HENKA_ERROR_LIMIT;
        henka_skeletal_contact previous={0};
        for (size_t i=0;i<(size_t)contacts && result==HENKA_SUCCESS;++i)
        {
            char record[CONTACT_BYTES+1U];
            if (fread(record,1U,CONTACT_BYTES,file)!=CONTACT_BYTES) {result=HENKA_ERROR_ASSET_SOURCE;break;}
            record[CONTACT_BYTES]=0;
            result=contact_read(candidate,record,&previous,i!=0U);
        }
    }
    if (result==HENKA_SUCCESS && (fgetc(file)!=EOF || ferror(file)))
        result=HENKA_ERROR_ASSET_SOURCE;
    henka_skeleton_destroy(&rig);
    if (result==HENKA_SUCCESS) *out=candidate;
    else henka_skeletal_clip_destroy(candidate);
    return result;
}

henka_result henka_skeletal_clip_save_file(const henka_skeletal_clip* clip,const char* path)
{
    if (!clip || !path || !path[0] || !clip_platform()) return HENKA_ERROR_INVALID_ARGUMENT;
    if (henka_skeletal_clip_get_contact_count(clip) ||
        henka_skeletal_clip_get_key_count(clip)>CLIP_LEGACY_WRITE_COMPAT_KEYS)
        return henka_persistence_write_atomic_stream(path,clip_write_stream,clip);
    henka_settings* settings=NULL;
    henka_result r=henka_settings_create(&settings);
    if (r==HENKA_SUCCESS)
        r=henka_skeleton_write_settings(henka_skeletal_clip_get_skeleton(clip),settings);
    if (r==HENKA_SUCCESS) r=henka_settings_set_string(settings,"clip.version","1");
    if (r==HENKA_SUCCESS) r=clip_put_word(settings,"clip.duration",henka_skeletal_clip_get_duration(clip));
    const size_t count=henka_skeletal_clip_get_key_count(clip);
    if (r==HENKA_SUCCESS) r=clip_put_word(settings,"clip.count",(uint32_t)count);
    for (size_t i=0U;i<count && r==HENKA_SUCCESS;++i)
    {
        char name[48],text[CLIP_RECORD_BYTES];
        henka_skeletal_key key;
        r=henka_skeletal_clip_get_key(clip,i,&key);
        if (r!=HENKA_SUCCESS) break;
        if (!clip_key_name(name,sizeof(name),i)) {r=HENKA_ERROR_LIMIT;break;}
        clip_pack(&key,text);
        r=henka_settings_set_string(settings,name,text);
    }
    if (r==HENKA_SUCCESS) r=henka_settings_save_file(settings,path);
    henka_settings_destroy(settings);
    return r;
}

static henka_result clip_load_legacy(const char* path,henka_skeletal_clip** out)
{
    henka_settings* settings=NULL;
    henka_result r=henka_settings_create(&settings);
    if (r==HENKA_SUCCESS) r=henka_settings_load_file(settings,path);
    uint32_t duration=0U,count=0U;
    henka_skeleton rig={0};
    if (r==HENKA_SUCCESS)
    {
        const char* version=henka_settings_get_string(settings,"clip.version",NULL);
        if (!version || strcmp(version,"1")!=0 || !clip_get_word(settings,"clip.duration",&duration) ||
            !duration || !clip_get_word(settings,"clip.count",&count) ||
            (size_t)count>henka_settings_get_entry_count(settings)) r=HENKA_ERROR_ASSET_SOURCE;
    }
    if (r==HENKA_SUCCESS) r=henka_skeleton_read_settings(settings,&rig);
    henka_skeletal_clip* candidate=NULL;
    if (r==HENKA_SUCCESS) r=henka_skeletal_clip_create(&rig,duration,&candidate);
    uint32_t last_bone=0U,last_tick=0U;
    for (uint32_t i=0U;i<count && r==HENKA_SUCCESS;++i)
    {
        char name[48];
        henka_skeletal_key key;
        if (!clip_key_name(name,sizeof(name),i) ||
            !clip_unpack(henka_settings_get_string(settings,name,NULL),&key) ||
            key.bone>=rig.count || key.tick>duration ||
            (i && (key.bone<last_bone || (key.bone==last_bone && key.tick<=last_tick))))
        {r=HENKA_ERROR_ASSET_SOURCE;break;}
        r=henka_skeletal_clip_set_key(candidate,&key);
        last_bone=key.bone;last_tick=key.tick;
    }
    henka_settings_destroy(settings);
    henka_skeleton_destroy(&rig);
    if (r!=HENKA_SUCCESS) {henka_skeletal_clip_destroy(candidate);return r;}
    *out=candidate;
    return HENKA_SUCCESS;
}

henka_result henka_skeletal_clip_load_file(const char* path,henka_skeletal_clip** out)
{
    if (!out || *out || !path || !path[0] || !clip_platform())
        return HENKA_ERROR_INVALID_ARGUMENT;
    FILE* file=NULL;
#ifdef _WIN32
    if (fopen_s(&file,path,"rb")!=0) return HENKA_ERROR_ASSET_SOURCE;
#else
    file=fopen(path,"rb");
    if (!file) return HENKA_ERROR_ASSET_SOURCE;
#endif
    char magic[4];
    const size_t bytes=fread(magic,1U,sizeof(magic),file);
    const bool has_contacts=bytes==sizeof(magic) && memcmp(magic,"HCL3",4U)==0;
    const bool stream=has_contacts || (bytes==sizeof(magic) && memcmp(magic,"HCL2",4U)==0);
    henka_skeletal_clip* candidate=NULL;
    henka_result result=ferror(file)?HENKA_ERROR_ASSET_SOURCE:HENKA_SUCCESS;
    if (result==HENKA_SUCCESS && stream) result=clip_read_stream(file,has_contacts,&candidate);
    if (fclose(file)!=0 && result==HENKA_SUCCESS) result=HENKA_ERROR_ASSET_SOURCE;
    if (result==HENKA_SUCCESS && !stream) result=clip_load_legacy(path,&candidate);
    if (result==HENKA_SUCCESS) *out=candidate;
    else henka_skeletal_clip_destroy(candidate);
    return result;
}

henka_result henka_skeletal_clip_write_slot(const henka_skeletal_clip* clip,
    size_t slot,henka_settings* settings)
{
    if (!settings || !clip_platform()) return HENKA_ERROR_INVALID_ARGUMENT;
    char name[80],header[41];
    (void)snprintf(name,sizeof(name),"animation.slot.%zu",slot);
    if (!clip) return henka_settings_set_string(settings,name,"empty");
    const uint64_t count=(uint64_t)henka_skeletal_clip_get_key_count(clip);
    clip_hex(header,henka_skeletal_clip_get_duration(clip));
    clip_hex(header+8U,(uint32_t)(count>>32U));
    clip_hex(header+16U,(uint32_t)count);
    const uint64_t contacts=(uint64_t)henka_skeletal_clip_get_contact_count(clip);
    if (contacts) {clip_hex(header+24U,(uint32_t)(contacts>>32U));clip_hex(header+32U,(uint32_t)contacts);}
    header[contacts?40U:24U]=0;
    henka_result r=henka_settings_set_string(settings,name,header);
    for (size_t i=0;r==HENKA_SUCCESS && i<(size_t)count;++i)
    {
        henka_skeletal_key key;
        char record[CLIP_RECORD_BYTES];
        r=henka_skeletal_clip_get_key(clip,i,&key);
        if (r!=HENKA_SUCCESS) break;
        clip_pack(&key,record);
        (void)snprintf(name,sizeof(name),"animation.slot.%zu.key.%zu",slot,i);
        r=henka_settings_set_string(settings,name,record);
    }
    for (size_t i=0;r==HENKA_SUCCESS && i<(size_t)contacts;++i)
    {
        henka_skeletal_contact c;char record[CONTACT_BYTES+1U];
        r=henka_skeletal_clip_get_contact(clip,i,&c);
        if (r!=HENKA_SUCCESS) break;
        contact_pack(&c,record);
        (void)snprintf(name,sizeof(name),"animation.slot.%zu.contact.%zu",slot,i);
        r=henka_settings_set_string(settings,name,record);
    }
    return r;
}

henka_result henka_skeletal_clip_read_slot(const henka_settings* settings,
    size_t slot,const henka_skeleton* rig,henka_skeletal_clip** out)
{
    if (!settings || !rig || !out || *out || !clip_platform()) return HENKA_ERROR_INVALID_ARGUMENT;
    char name[80];
    (void)snprintf(name,sizeof(name),"animation.slot.%zu",slot);
    const char* header=henka_settings_get_string(settings,name,NULL);
    if (!header) return HENKA_ERROR_ASSET_SOURCE;
    if (!strcmp(header,"empty")) return HENKA_SUCCESS;
    uint32_t duration,high,low;
    const size_t header_length=strlen(header);
    if (!rig->count || (header_length!=24U && header_length!=40U) || !clip_unhex(header,&duration) || !duration ||
        !clip_unhex(header+8U,&high) || !clip_unhex(header+16U,&low))
        return HENKA_ERROR_ASSET_SOURCE;
    const uint64_t count=((uint64_t)high<<32U)|low;
    uint32_t ch=0,cl=0;
    if (header_length==40U && (!clip_unhex(header+24U,&ch) || !clip_unhex(header+32U,&cl) || (!ch && !cl)))
        return HENKA_ERROR_ASSET_SOURCE;
    const uint64_t contacts=((uint64_t)ch<<32U)|cl;
    const size_t entries=henka_settings_get_entry_count(settings);
    if (count>entries || contacts>entries-(size_t)count) return HENKA_ERROR_ASSET_SOURCE;
    henka_skeletal_clip* candidate=NULL;
    henka_result r=henka_skeletal_clip_create(rig,duration,&candidate);
    uint32_t last_bone=0,last_tick=0;
    for (size_t i=0;r==HENKA_SUCCESS && i<(size_t)count;++i)
    {
        henka_skeletal_key key;
        (void)snprintf(name,sizeof(name),"animation.slot.%zu.key.%zu",slot,i);
        if (!clip_unpack(henka_settings_get_string(settings,name,NULL),&key) ||
            key.bone>=rig->count || key.tick>duration ||
            (i && (key.bone<last_bone || (key.bone==last_bone && key.tick<=last_tick))))
        {
            r=HENKA_ERROR_ASSET_SOURCE;
            break;
        }
        r=henka_skeletal_clip_set_key(candidate,&key);
        last_bone=key.bone;
        last_tick=key.tick;
    }
    henka_skeletal_contact previous={0};
    for (size_t i=0;i<(size_t)contacts && r==HENKA_SUCCESS;++i)
    {
        (void)snprintf(name,sizeof(name),"animation.slot.%zu.contact.%zu",slot,i);
        r=contact_read(candidate,henka_settings_get_string(settings,name,NULL),&previous,i!=0U);
    }
    if (r!=HENKA_SUCCESS) henka_skeletal_clip_destroy(candidate);
    else *out=candidate;
    return r;
}

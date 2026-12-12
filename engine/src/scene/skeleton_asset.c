#include <henka/skeleton_asset.h>
#include "skeleton_asset_stream.h"

#include <float.h>
#include <stdio.h>
#include <string.h>

#define SKELETON_RECORD_WORDS 9U
#define SKELETON_RECORD_BYTES (8U*SKELETON_RECORD_WORDS+1U)

static bool skeleton_asset_platform(void)
{
    return sizeof(float)==sizeof(uint32_t) && FLT_RADIX==2 && FLT_MANT_DIG==24 && FLT_MAX_EXP==128;
}

static uint32_t skeleton_asset_bits(float v)
{
    uint32_t bits=0U;
    memcpy(&bits,&v,sizeof(bits));
    return bits;
}

static float skeleton_asset_float(uint32_t bits)
{
    float v=0.0f;
    memcpy(&v,&bits,sizeof(bits));
    return v;
}

static void skeleton_asset_hex(char* out,uint32_t v)
{
    const char digits[]="0123456789abcdef";
    for (size_t i=0U;i<8U;++i) out[i]=digits[(v>>((7U-i)*4U))&15U];
}

static bool skeleton_asset_unhex(const char* p,uint32_t* out)
{
    uint32_t v=0U;
    for (size_t i=0U;i<8U;++i)
    {
        uint32_t n;
        if (p[i]>='0' && p[i]<='9') n=(uint32_t)(p[i]-'0');
        else if (p[i]>='a' && p[i]<='f') n=(uint32_t)(p[i]-'a'+10);
        else return false;
        v=(v<<4U)|n;
    }
    *out=v;
    return true;
}

static void skeleton_asset_record(const henka_skeleton_bone* b,char* text)
{
    const uint32_t words[SKELETON_RECORD_WORDS]={b->parent,
        skeleton_asset_bits(b->rest.position.x),skeleton_asset_bits(b->rest.position.y),
        skeleton_asset_bits(b->rest.position.z),skeleton_asset_bits(b->rest.rotation.x),
        skeleton_asset_bits(b->rest.rotation.y),skeleton_asset_bits(b->rest.rotation.z),
        skeleton_asset_bits(b->rest.rotation.w),skeleton_asset_bits(b->length)};
    for (size_t i=0U;i<SKELETON_RECORD_WORDS;++i) skeleton_asset_hex(text+i*8U,words[i]);
    text[SKELETON_RECORD_BYTES-1U]='\0';
}

static bool skeleton_asset_parse(const char* text,henka_skeleton_bone* b)
{
    if (!text || strlen(text)!=SKELETON_RECORD_BYTES-1U) return false;
    uint32_t words[SKELETON_RECORD_WORDS];
    for (size_t i=0U;i<SKELETON_RECORD_WORDS;++i)
        if (!skeleton_asset_unhex(text+i*8U,&words[i])) return false;
    b->parent=words[0];
    b->rest=henka_transform_identity();
    b->rest.position=(henka_vec3){skeleton_asset_float(words[1]),
        skeleton_asset_float(words[2]),skeleton_asset_float(words[3])};
    b->rest.rotation=(henka_quat){skeleton_asset_float(words[4]),
        skeleton_asset_float(words[5]),skeleton_asset_float(words[6]),skeleton_asset_float(words[7])};
    b->length=skeleton_asset_float(words[8]);
    return true;
}

static bool skeleton_asset_key(char* out,size_t capacity,size_t i,const char* suffix)
{
    const int n=snprintf(out,capacity,"skeleton.bone.%zu.%s",i,suffix);
    return n>0 && (size_t)n<capacity;
}

henka_result henka_skeleton_write_settings(const henka_skeleton* s,henka_settings* settings)
{
    if (!settings || !skeleton_asset_platform() || !henka_skeleton_validate(s) || !s->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton_palette palette={0};
    henka_result r=henka_skeleton_evaluate(s,NULL,&palette);
    henka_skeleton_palette_destroy(&palette);
    if (r!=HENKA_SUCCESS) return r;
    char count[9];
    skeleton_asset_hex(count,(uint32_t)s->count);count[8]='\0';
    r=henka_settings_set_string(settings,"skeleton.version","1");
    if (r==HENKA_SUCCESS) r=henka_settings_set_string(settings,"skeleton.count",count);
    for (size_t i=0U;i<s->count && r==HENKA_SUCCESS;++i)
    {
        char key[64],record[SKELETON_RECORD_BYTES];
        if (!skeleton_asset_key(key,sizeof(key),i,"name")) return HENKA_ERROR_LIMIT;
        r=henka_settings_set_string(settings,key,s->bones[i].name);
        if (r!=HENKA_SUCCESS) break;
        if (!skeleton_asset_key(key,sizeof(key),i,"rest")) return HENKA_ERROR_LIMIT;
        skeleton_asset_record(&s->bones[i],record);
        r=henka_settings_set_string(settings,key,record);
    }
    return r;
}

/* Evaluate the complete decoded candidate before replacing an existing
 * owner. Structural/numeric defects are asset errors; resource failures
 * remain distinguishable so the caller can recover. */
static henka_result skeleton_asset_publish(henka_skeleton* candidate,henka_skeleton* out)
{
    henka_skeleton_palette palette={0};
    henka_result r=henka_skeleton_evaluate(candidate,NULL,&palette);
    henka_skeleton_palette_destroy(&palette);
    if (r==HENKA_SUCCESS)
    {
        henka_skeleton_destroy(out);
        *out=*candidate;
        *candidate=(henka_skeleton){0};
    }
    else if (r!=HENKA_ERROR_OUT_OF_MEMORY && r!=HENKA_ERROR_LIMIT)
        r=HENKA_ERROR_ASSET_SOURCE;
    return r;
}

henka_result henka_skeleton_read_settings(const henka_settings* settings,henka_skeleton* out)
{
    if (!settings || !out || !skeleton_asset_platform()) return HENKA_ERROR_INVALID_ARGUMENT;
    const char* version=henka_settings_get_string(settings,"skeleton.version",NULL);
    const char* count=henka_settings_get_string(settings,"skeleton.count",NULL);
    uint32_t n;
    if (!version || strcmp(version,"1")!=0 || !count || strlen(count)!=8U ||
        !skeleton_asset_unhex(count,&n) || !n)
        return HENKA_ERROR_ASSET_SOURCE;
    const size_t entries=henka_settings_get_entry_count(settings);
    /* Two distinct metadata keys and two distinct fields per joint. */
    if (entries<2U || (size_t)n>(entries-2U)/2U)
        return HENKA_ERROR_ASSET_SOURCE;
    henka_skeleton candidate={0};
    henka_result r=HENKA_SUCCESS;
    for (size_t i=0U;i<(size_t)n;++i)
    {
        char key[64];
        henka_skeleton_bone bone={0};
        if (!skeleton_asset_key(key,sizeof(key),i,"name")) {r=HENKA_ERROR_LIMIT;break;}
        const char* name=henka_settings_get_string(settings,key,NULL);
        if (!name || strlen(name)>=sizeof(bone.name)) {r=HENKA_ERROR_ASSET_SOURCE;break;}
        memcpy(bone.name,name,strlen(name)+1U);
        if (!skeleton_asset_key(key,sizeof(key),i,"rest")) {r=HENKA_ERROR_LIMIT;break;}
        if (!skeleton_asset_parse(henka_settings_get_string(settings,key,NULL),&bone))
        {r=HENKA_ERROR_ASSET_SOURCE;break;}
        /* Do not allocate from the declared count. Grow after receiving
         * each complete record. Final evaluation checks the entire rig. */
        r=henka_skeleton_reserve(&candidate,i+1U);
        if (r!=HENKA_SUCCESS) break;
        candidate.bones[candidate.count++]=bone;
    }
    if (r==HENKA_SUCCESS) r=skeleton_asset_publish(&candidate,out);
    henka_skeleton_destroy(&candidate);
    return r;
}

henka_result henka_skeleton_save_file(const henka_skeleton* s,const char* path)
{
    if (!path || !path[0]) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_settings* settings=NULL;
    henka_result r=henka_settings_create(&settings);
    if (r==HENKA_SUCCESS) r=henka_skeleton_write_settings(s,settings);
    if (r==HENKA_SUCCESS) r=henka_settings_save_file(settings,path);
    henka_settings_destroy(settings);
    return r;
}

henka_result henka_skeleton_load_file(const char* path,henka_skeleton* out)
{
    if (!path || !path[0] || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_settings* settings=NULL;
    henka_result r=henka_settings_create(&settings);
    if (r==HENKA_SUCCESS) r=henka_settings_load_file(settings,path);
    if (r==HENKA_SUCCESS) r=henka_skeleton_read_settings(settings,out);
    henka_settings_destroy(settings);
    return r;
}

/* The stream contains an eight-digit count followed by length-prefixed names
 * and the existing fixed-width rest records. No native structure is persisted. */
henka_result henka_skeleton_write_asset_stream(const henka_skeleton* skeleton, FILE* file)
{
    if (!file || !skeleton_asset_platform() || !henka_skeleton_validate(skeleton) ||
        !skeleton->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton_palette palette={0};
    henka_result result = henka_skeleton_evaluate(skeleton,NULL,&palette);
    henka_skeleton_palette_destroy(&palette);
    if (result != HENKA_SUCCESS) return result;
    char word[8];
    skeleton_asset_hex(word,(uint32_t)skeleton->count);
    if (fwrite(word,1U,sizeof(word),file)!=sizeof(word)) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<skeleton->count;++i)
    {
        const henka_skeleton_bone* bone=&skeleton->bones[i];
        const size_t length=strlen(bone->name);
        char record[SKELETON_RECORD_BYTES];
        skeleton_asset_hex(word,(uint32_t)length);
        skeleton_asset_record(bone,record);
        if (fwrite(word,1U,sizeof(word),file)!=sizeof(word) ||
            fwrite(bone->name,1U,length,file)!=length ||
            fwrite(record,1U,sizeof(record)-1U,file)!=sizeof(record)-1U)
            return HENKA_ERROR_ASSET_SOURCE;
    }
    return HENKA_SUCCESS;
}

henka_result henka_skeleton_read_asset_stream(FILE* file, henka_skeleton* out)
{
    if (!file || !out || !skeleton_asset_platform()) return HENKA_ERROR_INVALID_ARGUMENT;
    char word[8];
    uint32_t count;
    if (fread(word,1U,sizeof(word),file)!=sizeof(word) ||
        !skeleton_asset_unhex(word,&count) || !count)
        return HENKA_ERROR_ASSET_SOURCE;
    henka_skeleton candidate={0};
    henka_result r=HENKA_SUCCESS;
    for (size_t i=0U;i<(size_t)count;++i)
    {
        uint32_t length;
        henka_skeleton_bone bone={0};
        char record[SKELETON_RECORD_BYTES];
        if (fread(word,1U,sizeof(word),file)!=sizeof(word) ||
            !skeleton_asset_unhex(word,&length) || !length || length>=sizeof(bone.name) ||
            fread(bone.name,1U,length,file)!=length || memchr(bone.name,'\0',length) ||
            fread(record,1U,sizeof(record)-1U,file)!=sizeof(record)-1U)
        {r=HENKA_ERROR_ASSET_SOURCE;break;}
        bone.name[length]='\0';
        record[sizeof(record)-1U]='\0';
        if (!skeleton_asset_parse(record,&bone)) {r=HENKA_ERROR_ASSET_SOURCE;break;}
        r=henka_skeleton_reserve(&candidate,i+1U);
        if (r!=HENKA_SUCCESS) break;
        candidate.bones[candidate.count++]=bone;
    }
    if (r==HENKA_SUCCESS) r=skeleton_asset_publish(&candidate,out);
    henka_skeleton_destroy(&candidate);
    return r;
}

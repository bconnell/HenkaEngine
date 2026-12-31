#include <henka/authoring_morph.h>
#include <henka/memory.h>
#include "authoring_mesh_stream.h"
#include "../core/persistence_stream.h"
#include "../core/checked.h"

#include <float.h>
#include <math.h>
#include <string.h>

static bool morph_asset_platform(void)
{
    return sizeof(float)==sizeof(uint32_t) && FLT_RADIX==2 &&
        FLT_MANT_DIG==24 && FLT_MAX_EXP==128;
}

static bool write_u32(FILE* file,uint32_t word)
{
    unsigned char bytes[4];
    for (size_t i=0U;i<4U;++i) bytes[i]=(unsigned char)(word>>(8U*i));
    return fwrite(bytes,1U,sizeof(bytes),file)==sizeof(bytes);
}

static bool read_u32(FILE* file,uint32_t* word)
{
    unsigned char bytes[4];
    if (fread(bytes,1U,sizeof(bytes),file)!=sizeof(bytes)) return false;
    *word=0U;
    for (size_t i=0U;i<4U;++i) *word|=(uint32_t)bytes[i]<<(8U*i);
    return true;
}

static bool write_float(FILE* file,float value)
{
    uint32_t word;
    memcpy(&word,&value,sizeof(word));
    return write_u32(file,word);
}

static bool read_float(FILE* file,float* value)
{
    uint32_t word;
    if (!read_u32(file,&word)) return false;
    memcpy(value,&word,sizeof(word));
    return isfinite(*value);
}

typedef struct morph_asset_context
{
    const henka_authoring_morph_set* set;
    const henka_authoring_morph_selection* values;
    size_t count;
} morph_asset_context;

static henka_result morph_write_asset(FILE* file,const void* context)
{
    const morph_asset_context* asset=context;
    if (fwrite("HMRP",1U,4U,file)!=4U || !write_u32(file,1U))
        return HENKA_ERROR_ASSET_SOURCE;
    henka_result result=henka_authoring_mesh_write_stream(
        henka_authoring_morph_set_get_rest(asset->set),file);
    if (result!=HENKA_SUCCESS) return result;
    if (!write_u32(file,(uint32_t)asset->count)) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<asset->count;++i)
    {
        henka_authoring_morph_target target={0};
        result=henka_authoring_morph_set_get_target_at(asset->set,i,&target);
        if (result!=HENKA_SUCCESS) return result;
        const size_t length=strlen(target.name);
        if (length>UINT32_MAX || target.delta_count>UINT32_MAX)
            return HENKA_ERROR_NUMERIC_RANGE;
        if (!write_u32(file,(uint32_t)target.id) ||
            !write_u32(file,(uint32_t)(target.id>>32U)) ||
            !write_float(file,target.minimum) || !write_float(file,target.maximum) ||
            !write_u32(file,(uint32_t)length) ||
            fwrite(target.name,1U,length,file)!=length ||
            !write_u32(file,(uint32_t)target.delta_count))
            return HENKA_ERROR_ASSET_SOURCE;
        for (size_t j=0U;j<target.delta_count;++j)
        {
            const henka_authoring_morph_delta* delta=&target.deltas[j];
            if (!write_u32(file,delta->vertex_id) ||
                !write_float(file,delta->offset.x) || !write_float(file,delta->offset.y) ||
                !write_float(file,delta->offset.z)) return HENKA_ERROR_ASSET_SOURCE;
        }
        if (!write_float(file,asset->values[i].value)) return HENKA_ERROR_ASSET_SOURCE;
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_morph_preset_save_new(
    const henka_authoring_morph_set* set,
    const henka_authoring_morph_selection* selections,size_t selection_count,
    const char* path)
{
    if (set==NULL || path==NULL || *path=='\0' || !morph_asset_platform())
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t count=henka_authoring_morph_set_get_target_count(set);
    if (count>UINT32_MAX || count>SIZE_MAX/sizeof(henka_authoring_morph_selection))
        return HENKA_ERROR_NUMERIC_RANGE;
    /* Admission uses the exact same native geometry evaluation as preview. */
    henka_authoring_mesh* witness=NULL;
    henka_result result=henka_authoring_morph_set_evaluate(set,selections,selection_count,&witness);
    henka_authoring_mesh_destroy(witness);
    if (result!=HENKA_SUCCESS) return result;

    henka_authoring_morph_selection* values=NULL;
    if (count>0U)
    {
        values=henka_calloc(count,sizeof(*values));
        if (values==NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (size_t i=0U;i<count;++i)
    {
        henka_authoring_morph_target target={0};
        result=henka_authoring_morph_set_get_target_at(set,i,&target);
        if (result!=HENKA_SUCCESS) goto done;
        values[i].id=target.id;
    }
    for (size_t i=0U;i<selection_count;++i)
    {
        /* Already validated: values are unique and inside the authored range. */
        size_t lo=0U,hi=count;
        while (lo<hi)
        {
            const size_t mid=lo+(hi-lo)/2U;
            if (values[mid].id<selections[i].id) lo=mid+1U;
            else hi=mid;
        }
        if (lo==count || values[lo].id!=selections[i].id)
        {result=HENKA_ERROR_INVALID_STATE;goto done;}
        values[lo].value=selections[i].value;
    }
    {
        const morph_asset_context asset={set,values,count};
        result=henka_persistence_write_atomic_stream_new(path,morph_write_asset,&asset);
    }
done:
    henka_free(values);
    return result;
}

/* Grow only after actual bytes have been consumed. Declared lengths or
 * counts alone never cause large up-front allocations for malformed input. */
static henka_result ensure_space(void* old,size_t* capacity,
    size_t required,size_t element_size,void** out)
{
    if (required<=*capacity)
    {
        *out=old;
        return HENKA_SUCCESS;
    }
    size_t next;
    if (!henka_checked_capacity(*capacity,required,1U,SIZE_MAX/element_size,&next))
        return HENKA_ERROR_NUMERIC_RANGE;
    void* block=henka_realloc(old,next*element_size);
    if (block==NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    *out=block;
    *capacity=next;
    return HENKA_SUCCESS;
}

static henka_result read_name(FILE* file,uint32_t declared,char** out)
{
    if (declared==0U || (uint64_t)declared+1U>SIZE_MAX)
        return HENKA_ERROR_ASSET_SOURCE;
    char* name=NULL;
    size_t capacity=0U,offset=0U;
    while (offset<(size_t)declared)
    {
        unsigned char chunk[256];
        size_t length=(size_t)declared-offset;
        if (length>sizeof(chunk)) length=sizeof(chunk);
        if (fread(chunk,1U,length,file)!=length)
        {henka_free(name);return HENKA_ERROR_ASSET_SOURCE;}
        for (size_t j=0U;j<length;++j)
            if (chunk[j]<32U || chunk[j]==127U)
            {henka_free(name);return HENKA_ERROR_ASSET_SOURCE;}
        void* grown=NULL;
        henka_result result=ensure_space(name,&capacity,offset+length+1U,1U,&grown);
        if (result!=HENKA_SUCCESS)
        {henka_free(name);return result;}
        name=grown;
        memcpy(name+offset,chunk,length);
        offset+=length;
    }
    name[offset]='\0';
    *out=name;
    return HENKA_SUCCESS;
}

static henka_result read_deltas(FILE* file,uint32_t declared,size_t maximum,
    henka_authoring_morph_delta** out)
{
    if (declared==0U || declared>maximum)
        return HENKA_ERROR_ASSET_SOURCE;
    henka_authoring_morph_delta* deltas=NULL;
    size_t capacity=0U;
    for (size_t i=0U;i<(size_t)declared;++i)
    {
        henka_authoring_morph_delta value={0};
        if (!read_u32(file,&value.vertex_id) ||
            !read_float(file,&value.offset.x) || !read_float(file,&value.offset.y) ||
            !read_float(file,&value.offset.z) ||
            (i>0U && value.vertex_id<=deltas[i-1U].vertex_id))
        {henka_free(deltas);return HENKA_ERROR_ASSET_SOURCE;}
        void* grown=NULL;
        henka_result result=ensure_space(deltas,&capacity,i+1U,sizeof(*deltas),&grown);
        if (result!=HENKA_SUCCESS)
        {henka_free(deltas);return result;}
        deltas=grown;
        deltas[i]=value;
    }
    *out=deltas;
    return HENKA_SUCCESS;
}

static henka_result morph_read_asset(FILE* file,henka_authoring_morph_set** out_set,
    henka_authoring_morph_selection** out_values,size_t* out_count)
{
    char magic[4];
    uint32_t version=0U,declared=0U;
    if (fread(magic,1U,4U,file)!=4U || memcmp(magic,"HMRP",4U)!=0 ||
        !read_u32(file,&version) || version!=1U)
        return HENKA_ERROR_ASSET_SOURCE;
    henka_authoring_mesh* rest=NULL;
    henka_authoring_morph_set* set=NULL;
    henka_authoring_morph_selection* values=NULL;
    size_t capacity=0U;
    henka_result result=henka_authoring_mesh_read_stream_new(file,false,&rest);
    if (result!=HENKA_SUCCESS) goto done;
    if (!read_u32(file,&declared))
    {result=HENKA_ERROR_ASSET_SOURCE;goto done;}
    const size_t vertices=henka_authoring_mesh_get_counts(rest).vertices;
    result=henka_authoring_morph_set_create(rest,&set);
    if (result!=HENKA_SUCCESS) goto done;
    henka_authoring_mesh_destroy(rest);
    rest=NULL;
    for (size_t i=0U;i<(size_t)declared;++i)
    {
        uint32_t low,high,name_length,delta_count;
        henka_authoring_morph_target target={0};
        char* name=NULL;
        henka_authoring_morph_delta* deltas=NULL;
        float value=0.0f;
        if (!read_u32(file,&low) || !read_u32(file,&high) ||
            !read_float(file,&target.minimum) || !read_float(file,&target.maximum) ||
            !read_u32(file,&name_length))
        {result=HENKA_ERROR_ASSET_SOURCE;goto done;}
        target.id=(uint64_t)low | ((uint64_t)high<<32U);
        if (target.id==0U || (i>0U && target.id<=values[i-1U].id))
        {result=HENKA_ERROR_ASSET_SOURCE;goto done;}
        result=read_name(file,name_length,&name);
        if (result!=HENKA_SUCCESS) goto done;
        if (!read_u32(file,&delta_count))
        {henka_free(name);result=HENKA_ERROR_ASSET_SOURCE;goto done;}
        result=read_deltas(file,delta_count,vertices,&deltas);
        if (result!=HENKA_SUCCESS)
        {henka_free(name);goto done;}
        if (!read_float(file,&value))
        {henka_free(name);henka_free(deltas);result=HENKA_ERROR_ASSET_SOURCE;goto done;}
        target.name=name;target.deltas=deltas;target.delta_count=delta_count;
        result=henka_authoring_morph_set_add_target(set,&target);
        henka_free(name);henka_free(deltas);
        if (result!=HENKA_SUCCESS) goto done;
        void* grown=NULL;
        result=ensure_space(values,&capacity,i+1U,sizeof(*values),&grown);
        if (result!=HENKA_SUCCESS) goto done;
        values=grown;
        values[i]=(henka_authoring_morph_selection){target.id,value};
    }
    if (fgetc(file)!=EOF || ferror(file))
    {result=HENKA_ERROR_ASSET_SOURCE;goto done;}
    {
        henka_authoring_mesh* witness=NULL;
        result=henka_authoring_morph_set_evaluate(set,values,declared,&witness);
        henka_authoring_mesh_destroy(witness);
    }
done:
    henka_authoring_mesh_destroy(rest);
    if (result!=HENKA_SUCCESS)
    {
        henka_authoring_morph_set_destroy(set);henka_free(values);
        return result;
    }
    *out_set=set;*out_values=values;*out_count=declared;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_morph_preset_load(
    const char* path,henka_authoring_morph_set** out_set,
    henka_authoring_morph_selection** out_selections,size_t* out_selection_count)
{
    if (path==NULL || *path=='\0' || out_set==NULL || *out_set!=NULL ||
        out_selections==NULL || *out_selections!=NULL || out_selection_count==NULL ||
        *out_selection_count!=0U || !morph_asset_platform())
        return HENKA_ERROR_INVALID_ARGUMENT;
    FILE* file=NULL;
#ifdef _WIN32
    if (fopen_s(&file,path,"rb")!=0) return HENKA_ERROR_ASSET_SOURCE;
#else
    file=fopen(path,"rb");
    if (file==NULL) return HENKA_ERROR_ASSET_SOURCE;
#endif
    henka_authoring_morph_set* set=NULL;
    henka_authoring_morph_selection* values=NULL;
    size_t count=0U;
    henka_result result=morph_read_asset(file,&set,&values,&count);
    if (fclose(file)!=0 && result==HENKA_SUCCESS) result=HENKA_ERROR_ASSET_SOURCE;
    if (result!=HENKA_SUCCESS)
    {
        henka_authoring_morph_set_destroy(set);henka_free(values);
        return result;
    }
    *out_set=set;*out_selections=values;*out_selection_count=count;
    return HENKA_SUCCESS;
}

#include <henka/star_catalog_asset.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include "star_catalog_internal.h"
#include "persistence_stream.h"
#include <float.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
_Static_assert(CHAR_BIT==8 && FLT_RADIX==2 && sizeof(float)==4 && FLT_MANT_DIG==24 &&
    FLT_MAX_EXP==128 && sizeof(double)==8 && DBL_MANT_DIG==53 && DBL_MAX_EXP==1024,
    "HSTR requires IEEE binary32 and binary64");
static void put(unsigned char* p,uint64_t v,unsigned int n)
{
    for (unsigned int i=0;i<n;++i) p[i]=(unsigned char)(v>>(8U*i));
}
static uint64_t get(const unsigned char* p,unsigned int n)
{
    uint64_t v=0;
    for (unsigned int i=0;i<n;++i) v|=(uint64_t)p[i]<<(8U*i);
    return v;
}
static uint32_t crc(const unsigned char* p,size_t n)
{
    uint32_t v=UINT32_MAX;
    for (size_t i=0;i<n;++i)
    {
        v^=p[i];
        for (unsigned int j=0;j<8U;++j) v=(v>>1U)^((v&1U)?UINT32_C(0xedb88320):0U);
    }
    return ~v;
}
static void write_entry(unsigned char* p,const henka_star_catalog_entry* e)
{
    uint64_t a,b; uint32_t m;
    memcpy(&a,&e->right_ascension_degrees,8U); memcpy(&b,&e->declination_degrees,8U);
    memcpy(&m,&e->magnitude,4U);
    put(p,e->id,8U); put(p+8U,a,8U); put(p+16U,b,8U); put(p+24U,m,4U);
}
static henka_star_catalog_entry read_entry(const unsigned char* p)
{
    henka_star_catalog_entry e={0};
    const uint64_t a=get(p+8U,8U),b=get(p+16U,8U);
    const uint32_t m=(uint32_t)get(p+24U,4U);
    e.id=get(p,8U); memcpy(&e.right_ascension_degrees,&a,8U);
    memcpy(&e.declination_degrees,&b,8U); memcpy(&e.magnitude,&m,4U);
    return e;
}
henka_result henka_star_catalog_asset_encode(const henka_star_catalog_entry* entries,
    size_t count,void* bytes,size_t capacity,size_t* out_size)
{
    if (count>HENKA_STAR_CATALOG_MAX_ENTRIES || (!entries && count) || (!bytes && capacity) || !out_size ||
        catalog_overlap(entries,count*sizeof(*entries),bytes,capacity) ||
        catalog_overlap(entries,count*sizeof(*entries),out_size,sizeof(*out_size)) ||
        catalog_overlap(bytes,capacity,out_size,sizeof(*out_size))) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
        if (!catalog_entry_valid(&entries[i],i?entries[i-1U].id:0U)) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t size=16U+28U*count;
    *out_size=size;
    if (!bytes) return HENKA_SUCCESS;
    if (capacity<size) return HENKA_ERROR_LIMIT;
    unsigned char* p=bytes;
    memcpy(p,"HSTR",4U); put(p+4U,HENKA_STAR_CATALOG_ASSET_VERSION,4U); put(p+8U,count,4U);
    for (size_t i=0;i<count;++i) write_entry(p+12U+28U*i,&entries[i]);
    put(p+size-4U,crc(p,size-4U),4U);
    return HENKA_SUCCESS;
}
static bool load_storage_valid(const void* bytes,size_t size,henka_star_catalog_entry* entries,
    size_t capacity,const size_t* out_count)
{
    return bytes && capacity<=HENKA_STAR_CATALOG_MAX_ENTRIES && (entries || !capacity) && out_count &&
        !catalog_overlap(bytes,size,entries,capacity*sizeof(*entries)) &&
        !catalog_overlap(bytes,size,out_count,sizeof(*out_count)) &&
        !catalog_overlap(entries,capacity*sizeof(*entries),out_count,sizeof(*out_count));
}
henka_result henka_star_catalog_asset_decode(const void* bytes,size_t size,
    henka_star_catalog_entry* entries,size_t capacity,size_t* out_count)
{
    if (!load_storage_valid(bytes,size,entries,capacity,out_count)) return HENKA_ERROR_INVALID_ARGUMENT;
    const unsigned char* p=bytes;
    if (size<16U || size>HENKA_STAR_CATALOG_ASSET_MAX_BYTES || memcmp(p,"HSTR",4U)!=0 ||
        get(p+4U,4U)!=HENKA_STAR_CATALOG_ASSET_VERSION) return HENKA_ERROR_ASSET_SOURCE;
    const uint64_t count=get(p+8U,4U);
    if (count>HENKA_STAR_CATALOG_MAX_ENTRIES || size!=16U+28U*(size_t)count ||
        get(p+size-4U,4U)!=crc(p,size-4U)) return HENKA_ERROR_ASSET_SOURCE;
    uint64_t previous=0;
    for (size_t i=0;i<(size_t)count;++i)
    {
        const henka_star_catalog_entry e=read_entry(p+12U+28U*i);
        if (!catalog_entry_valid(&e,previous)) return HENKA_ERROR_ASSET_SOURCE;
        previous=e.id;
    }
    *out_count=(size_t)count;
    if (!entries) return HENKA_SUCCESS;
    if (capacity<(size_t)count) return HENKA_ERROR_LIMIT;
    for (size_t i=0;i<(size_t)count;++i) entries[i]=read_entry(p+12U+28U*i);
    return HENKA_SUCCESS;
}
typedef struct star_catalog_asset_source
{
    const henka_star_catalog_entry* entries;
    size_t count;
} star_catalog_asset_source;

static henka_result encode_asset(const void* source,void* bytes,size_t capacity,size_t* size)
{
    const star_catalog_asset_source* input=source;
    return henka_star_catalog_asset_encode(input->entries,input->count,bytes,capacity,size);
}

static henka_result save_asset(const henka_star_catalog_entry* entries,
    size_t count,const char* root,const char* relative,void* scratch,size_t capacity,bool replace)
{
    const star_catalog_asset_source source={entries,count};
    return henka_persistence_write_confined_asset(root,relative,".hstr-tmp",&source,
        scratch,capacity,encode_asset,replace);
}
henka_result henka_star_catalog_asset_save(const henka_star_catalog_entry* entries,
    size_t count,const char* root,const char* relative,void* scratch,size_t capacity)
{
    return save_asset(entries,count,root,relative,scratch,capacity,true);
}
henka_result henka_star_catalog_asset_create(const henka_star_catalog_entry* entries,
    size_t count,const char* root,const char* relative,void* scratch,size_t capacity)
{
    return save_asset(entries,count,root,relative,scratch,capacity,false);
}
henka_result henka_star_catalog_asset_load(const char* root,const char* relative,
    void* scratch,size_t scratch_capacity,henka_star_catalog_entry* entries,size_t capacity,size_t* out_count)
{
    const size_t limit=scratch_capacity<HENKA_STAR_CATALOG_ASSET_MAX_BYTES?scratch_capacity:HENKA_STAR_CATALOG_ASSET_MAX_BYTES;
    if (!root || !relative || !*relative || !limit || !load_storage_valid(scratch,limit,entries,capacity,out_count))
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t size=0;
    const henka_result r=henka_persistence_read_confined_bytes(root,relative,scratch,limit,&size);
    if (r!=HENKA_SUCCESS) return r;
    return henka_star_catalog_asset_decode(scratch,size,entries,capacity,out_count);
}

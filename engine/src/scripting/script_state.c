#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <henka/script_state.h>
#include "script_state_internal.h"

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif


#include <henka/memory.h>
#include <henka/persistence.h>
#include "../core/persistence_stream.h"

#define HENKA_SCRIPT_STATE_MAGIC UINT32_C(0x31534B48)
#define HENKA_SCRIPT_STATE_HEADER_BYTES 16U
#define HENKA_SCRIPT_STATE_RECORD_BYTES 40U
typedef struct henka_script_state_entry
{
    henka_script_state_identity identity;
    uint32_t key;
    henka_script_state_value value;
} henka_script_state_entry;

struct henka_script_state_store
{
    size_t count;
    henka_script_weather_checkpoint weather;
    henka_script_state_entry entries[HENKA_SCRIPT_STATE_MAX_VALUES];
};

static bool henka_script_state_identity_is_valid(
    henka_script_state_identity identity)
{
    return identity.entity_id != 0U && identity.behavior_id != 0U;
}

/* The on-disk representation holds the numeric binary64 bits in two
 * little-endian words, not native double alignment or byte order. */
_Static_assert(sizeof(double)==sizeof(uint64_t) && DBL_MANT_DIG==53 && DBL_MAX_EXP==1024 && FLT_RADIX==2,
    "Host float64 State requires IEEE binary64.");

static double state_float64_decode(const uint32_t words[2])
{
    const uint64_t bits=(uint64_t)words[0]|((uint64_t)words[1]<<32U);
    double value;
    memcpy(&value,&bits,sizeof(value));
    return value;
}

static bool state_type_is_host(henka_script_state_value_type type)
{
    return type==HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS || type==HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64;
}

static bool henka_script_state_value_is_valid(
    henka_script_state_value value)
{
    switch (value.type)
    {
        case HENKA_SCRIPT_STATE_VALUE_BOOL:
            return value.as.boolean == false || value.as.boolean == true;
        case HENKA_SCRIPT_STATE_VALUE_I32:
        case HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS:
            return true;
        case HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64:
            return isfinite(state_float64_decode(value.as.float64_words)) != 0;
        case HENKA_SCRIPT_STATE_VALUE_FLOAT32:
            return isfinite(value.as.f32) != 0;
        case HENKA_SCRIPT_STATE_VALUE_VEC3:
            return isfinite(value.as.vec3.x) != 0 &&
                isfinite(value.as.vec3.y) != 0 &&
                isfinite(value.as.vec3.z) != 0;
        default:
            return false;
    }
}

static bool henka_script_state_entry_matches(
    const henka_script_state_entry* entry,
    henka_script_state_identity identity,
    uint32_t key)
{
    return entry != NULL &&
        entry->identity.entity_id == identity.entity_id &&
        entry->identity.behavior_id == identity.behavior_id &&
        entry->key == key;
}

static size_t henka_script_state_find_index(
    const henka_script_state_store* store,
    henka_script_state_identity identity,
    uint32_t key)
{
    size_t index;
    if (store == NULL)
    {
        return SIZE_MAX;
    }
    for (index = 0U; index < store->count; ++index)
    {
        if (henka_script_state_entry_matches(
                &store->entries[index], identity, key))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

henka_result henka_script_state_store_create(
    henka_script_state_store** out_store)
{
    henka_script_state_store* store;
    if (out_store == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_store = NULL;
    store = (henka_script_state_store*)henka_calloc(1U, sizeof(*store));
    if (store == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    *out_store = store;
    return HENKA_SUCCESS;
}

henka_result henka_script_state_store_clone(
    const henka_script_state_store* source,
    henka_script_state_store** out_store)
{
    henka_script_state_store* clone = NULL;
    henka_result result;
    if (out_store == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_store = NULL;
    if (source == NULL || source->count > HENKA_SCRIPT_STATE_MAX_VALUES)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_script_state_store_create(&clone);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    memcpy(clone, source, sizeof(*clone));
    *out_store = clone;
    return HENKA_SUCCESS;
}

henka_result henka_script_state_store_commit_candidate(
    henka_script_state_store* destination,const henka_script_state_store* candidate)
{
    if (!destination || !candidate || destination==candidate ||
        candidate->count>HENKA_SCRIPT_STATE_MAX_VALUES) return HENKA_ERROR_INVALID_ARGUMENT;
    memcpy(destination,candidate,sizeof(*destination));
    return HENKA_SUCCESS;
}

void henka_script_state_store_destroy(
    henka_script_state_store* store)
{
    henka_free(store);
}

void henka_script_state_store_clear(
    henka_script_state_store* store)
{
    if (store != NULL)
    {
        memset(store->entries, 0, sizeof(store->entries));
        store->count = 0U;
        store->weather=(henka_script_weather_checkpoint){0};
    }
}

henka_result henka_script_state_store_set(
    henka_script_state_store* store,
    henka_script_state_identity identity,
    uint32_t key,
    henka_script_state_value value)
{
    size_t index;
    if (store == NULL || !henka_script_state_identity_is_valid(identity) ||
        key == 0U || !henka_script_state_value_is_valid(value) ||
        (store->weather.relative_path[0]&&state_type_is_host(value.type)))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    index = henka_script_state_find_index(store, identity, key);
    if (index == SIZE_MAX)
    {
        if (store->count >= HENKA_SCRIPT_STATE_MAX_VALUES)
        {
            return HENKA_ERROR_LIMIT;
        }
        index = store->count++;
        store->entries[index].identity = identity;
        store->entries[index].key = key;
    }
    else
    {
        const henka_script_state_value old=store->entries[index].value;
        if(old.type!=value.type && (state_type_is_host(old.type)||state_type_is_host(value.type)))
            return HENKA_ERROR_INVALID_STATE;
        if(old.type==HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS &&
            (value.as.time_ns_words[1]<old.as.time_ns_words[1] ||
            (value.as.time_ns_words[1]==old.as.time_ns_words[1] && value.as.time_ns_words[0]<old.as.time_ns_words[0])))
            return HENKA_ERROR_INVALID_STATE;
    }
    store->entries[index].value = value;
    return HENKA_SUCCESS;
}

henka_result henka_script_state_store_get(
    const henka_script_state_store* store,
    henka_script_state_identity identity,
    uint32_t key,
    henka_script_state_value* out_value,
    bool* out_present)
{
    size_t index;
    if (out_value != NULL)
    {
        *out_value = (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_NONE};
    }
    if (out_present != NULL)
    {
        *out_present = false;
    }
    if (store == NULL || !henka_script_state_identity_is_valid(identity) ||
        key == 0U || out_value == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    index = henka_script_state_find_index(store, identity, key);
    if (index == SIZE_MAX)
    {
        return HENKA_SUCCESS;
    }
    *out_value = store->entries[index].value;
    if (out_present != NULL)
    {
        *out_present = true;
    }
    return HENKA_SUCCESS;
}

henka_result henka_script_state_store_remove(
    henka_script_state_store* store,
    henka_script_state_identity identity,
    uint32_t key)
{
    size_t index;
    if (store == NULL || !henka_script_state_identity_is_valid(identity) ||
        key == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    index = henka_script_state_find_index(store, identity, key);
    if (index == SIZE_MAX)
    {
        return HENKA_SUCCESS;
    }
    if (index + 1U < store->count)
    {
        memmove(
            &store->entries[index],
            &store->entries[index + 1U],
            (store->count - index - 1U) * sizeof(store->entries[0]));
    }
    --store->count;
    memset(&store->entries[store->count], 0, sizeof(store->entries[0]));
    return HENKA_SUCCESS;
}

size_t henka_script_state_store_get_count(
    const henka_script_state_store* store)
{
    return store == NULL ? 0U : store->count;
}

static void henka_script_state_write_u32(
    unsigned char* destination,
    uint32_t value)
{
    destination[0] = (unsigned char)(value & 0xFFU);
    destination[1] = (unsigned char)((value >> 8U) & 0xFFU);
    destination[2] = (unsigned char)((value >> 16U) & 0xFFU);
    destination[3] = (unsigned char)((value >> 24U) & 0xFFU);
}

static void henka_script_state_write_u64(
    unsigned char* destination,
    uint64_t value)
{
    henka_script_state_write_u32(destination, (uint32_t)(value & UINT32_MAX));
    henka_script_state_write_u32(destination + 4U, (uint32_t)(value >> 32U));
}

static uint32_t henka_script_state_read_u32(
    const unsigned char* source)
{
    return (uint32_t)source[0] |
        ((uint32_t)source[1] << 8U) |
        ((uint32_t)source[2] << 16U) |
        ((uint32_t)source[3] << 24U);
}

static uint64_t henka_script_state_read_u64(
    const unsigned char* source)
{
    return (uint64_t)henka_script_state_read_u32(source) |
        ((uint64_t)henka_script_state_read_u32(source + 4U) << 32U);
}

static void henka_script_state_write_float(
    unsigned char* destination,
    float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    henka_script_state_write_u32(destination, bits);
}

static float henka_script_state_read_float(
    const unsigned char* source)
{
    const uint32_t bits = henka_script_state_read_u32(source);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static bool henka_script_state_size_add(
    size_t left,
    size_t right,
    size_t* out_sum)
{
    if (out_sum == NULL || right > SIZE_MAX - left)
    {
        return false;
    }
    *out_sum = left + right;
    return true;
}

static bool henka_script_state_size_for_count(
    uint32_t count,
    size_t* out_size)
{
    size_t records_size;
    if (count > HENKA_SCRIPT_STATE_MAX_VALUES || out_size == NULL ||
        (count != 0U && HENKA_SCRIPT_STATE_RECORD_BYTES >
            (SIZE_MAX - HENKA_SCRIPT_STATE_HEADER_BYTES) / count))
    {
        return false;
    }
    records_size = (size_t)count * HENKA_SCRIPT_STATE_RECORD_BYTES;
    return henka_script_state_size_add(
        HENKA_SCRIPT_STATE_HEADER_BYTES, records_size, out_size) &&
        *out_size <= HENKA_SCRIPT_STATE_MAX_FILE_BYTES;
}

henka_result henka_script_state_store_set_host_time_ns(henka_script_state_store* store,
    henka_script_state_identity identity,uint32_t key,uint64_t nanoseconds)
{
    uint64_t previous=0U;bool present=false;
    const henka_result result=henka_script_state_store_get_host_time_ns(store,identity,key,&previous,&present);
    if(result!=HENKA_SUCCESS)return result;
    if(present && nanoseconds<previous)return HENKA_ERROR_INVALID_STATE;
    return henka_script_state_store_set(store,identity,key,(henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS,
        {.time_ns_words={(uint32_t)nanoseconds,(uint32_t)(nanoseconds>>32U)}}});
}
henka_result henka_script_state_store_get_host_time_ns(const henka_script_state_store* store,
    henka_script_state_identity identity,uint32_t key,uint64_t* nanoseconds,bool* present)
{
    if(!nanoseconds || !present)return HENKA_ERROR_INVALID_ARGUMENT;
    *nanoseconds=0U;*present=false;
    henka_script_state_value value={0};
    const henka_result result=henka_script_state_store_get(store,identity,key,&value,present);
    if(result!=HENKA_SUCCESS)return result;
    if(*present && value.type!=HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS)
    {*present=false;return HENKA_ERROR_INVALID_STATE;}
    if(*present)*nanoseconds=(uint64_t)value.as.time_ns_words[0]|((uint64_t)value.as.time_ns_words[1]<<32U);
    return HENKA_SUCCESS;
}
size_t henka_script_state_store_get_host_time_count(const henka_script_state_store* store)
{
    size_t count=0U;
    if(store)
        for(size_t i=0U;i<store->count;++i)
            if(store->entries[i].value.type==HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS)++count;
    return count;
}

henka_result henka_script_state_store_set_host_float64(henka_script_state_store* store,
    henka_script_state_identity identity,uint32_t key,double value)
{
    if(!isfinite(value))return HENKA_ERROR_INVALID_ARGUMENT;
    uint64_t bits=0U;
    memcpy(&bits,&value,sizeof(bits));
    return henka_script_state_store_set(store,identity,key,(henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64,
        {.float64_words={(uint32_t)bits,(uint32_t)(bits>>32U)}}});
}

henka_result henka_script_state_store_get_host_float64(const henka_script_state_store* store,
    henka_script_state_identity identity,uint32_t key,double* out,bool* present)
{
    if(!out||!present)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=0.0;*present=false;
    henka_script_state_value value={0};
    const henka_result result=henka_script_state_store_get(store,identity,key,&value,present);
    if(result!=HENKA_SUCCESS)return result;
    if(*present && value.type!=HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64)
    {*present=false;return HENKA_ERROR_INVALID_STATE;}
    if(*present)*out=state_float64_decode(value.as.float64_words);
    return HENKA_SUCCESS;
}

size_t henka_script_state_store_get_host_float64_count(const henka_script_state_store* store)
{
    size_t count=0U;
    if(store)
        for(size_t i=0U;i<store->count;++i)
            if(store->entries[i].value.type==HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64)++count;
    return count;
}

static bool state_store_has_host_values(const henka_script_state_store* store)
{
    return henka_script_state_store_get_host_time_count(store)!=0U ||
        henka_script_state_store_get_host_float64_count(store)!=0U;
}

static void henka_script_state_encode_entry(
    unsigned char* destination,
    const henka_script_state_entry* entry)
{
    memset(destination, 0, HENKA_SCRIPT_STATE_RECORD_BYTES);
    henka_script_state_write_u64(destination, entry->identity.entity_id);
    henka_script_state_write_u64(destination + 8U, entry->identity.behavior_id);
    henka_script_state_write_u32(destination + 16U, entry->key);
    henka_script_state_write_u32(destination + 20U, (uint32_t)entry->value.type);
    switch (entry->value.type)
    {
        case HENKA_SCRIPT_STATE_VALUE_BOOL:
            henka_script_state_write_u32(destination + 24U, entry->value.as.boolean ? 1U : 0U);
            break;
        case HENKA_SCRIPT_STATE_VALUE_I32:
            henka_script_state_write_u32(destination + 24U, (uint32_t)entry->value.as.i32);
            break;
        case HENKA_SCRIPT_STATE_VALUE_FLOAT32:
            henka_script_state_write_float(destination + 24U, entry->value.as.f32);
            break;
        case HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64:
            henka_script_state_write_u32(destination+24U,entry->value.as.float64_words[0]);
            henka_script_state_write_u32(destination+28U,entry->value.as.float64_words[1]);
            break;
        case HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS:
            henka_script_state_write_u32(destination+24U,entry->value.as.time_ns_words[0]);
            henka_script_state_write_u32(destination+28U,entry->value.as.time_ns_words[1]);
            break;
        case HENKA_SCRIPT_STATE_VALUE_VEC3:
            henka_script_state_write_float(destination + 24U, entry->value.as.vec3.x);
            henka_script_state_write_float(destination + 28U, entry->value.as.vec3.y);
            henka_script_state_write_float(destination + 32U, entry->value.as.vec3.z);
            break;
        default:
            break;
    }
}

static bool henka_script_state_decode_entry(
    const unsigned char* source,henka_script_state_value_type max_type,
    henka_script_state_entry* out_entry)
{
    const uint32_t type = henka_script_state_read_u32(source + 20U);
    const uint32_t scalar = henka_script_state_read_u32(source + 24U);
    if (out_entry == NULL ||
        henka_script_state_read_u32(source + 36U) != 0U ||
        !henka_script_state_identity_is_valid((henka_script_state_identity){
            henka_script_state_read_u64(source),
            henka_script_state_read_u64(source + 8U)}) ||
        henka_script_state_read_u32(source + 16U) == 0U ||
        type <= HENKA_SCRIPT_STATE_VALUE_NONE ||
        type > (uint32_t)max_type)
    {
        return false;
    }
    *out_entry = (henka_script_state_entry){
        {
            henka_script_state_read_u64(source),
            henka_script_state_read_u64(source + 8U)},
        henka_script_state_read_u32(source + 16U),
        {(henka_script_state_value_type)type, {.i32 = 0}}};
    switch (out_entry->value.type)
    {
        case HENKA_SCRIPT_STATE_VALUE_BOOL:
            if (scalar > 1U)
            {
                return false;
            }
            out_entry->value.as.boolean = scalar != 0U;
            break;
        case HENKA_SCRIPT_STATE_VALUE_I32:
            memcpy(&out_entry->value.as.i32, &scalar, sizeof(scalar));
            break;
        case HENKA_SCRIPT_STATE_VALUE_FLOAT32:
            out_entry->value.as.f32 = henka_script_state_read_float(source + 24U);
            break;
        case HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64:
            if(henka_script_state_read_u32(source+32U)!=0U)return false;
            out_entry->value.as.float64_words[0]=scalar;
            out_entry->value.as.float64_words[1]=henka_script_state_read_u32(source+28U);
            break;
        case HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS:
            if(henka_script_state_read_u32(source+32U)!=0U)return false;
            out_entry->value.as.time_ns_words[0]=scalar;
            out_entry->value.as.time_ns_words[1]=henka_script_state_read_u32(source+28U);
            break;
        case HENKA_SCRIPT_STATE_VALUE_VEC3:
            out_entry->value.as.vec3.x = henka_script_state_read_float(source + 24U);
            out_entry->value.as.vec3.y = henka_script_state_read_float(source + 28U);
            out_entry->value.as.vec3.z = henka_script_state_read_float(source + 32U);
            break;
        default:
            return false;
    }
    return henka_script_state_value_is_valid(out_entry->value);
}

static henka_result henka_script_state_resolve_path(
    const char* project_root,
    const char* relative_path,
    char** out_path)
{
    if (project_root == NULL || project_root[0] == '\0' ||
        relative_path == NULL || relative_path[0] == '\0' || out_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_path_resolve_confined(project_root, relative_path, out_path);
}

typedef struct henka_script_state_write_context
{
    const unsigned char* bytes;
    size_t size;
} henka_script_state_write_context;

static henka_result henka_script_state_write_stream(FILE* file, const void* context)
{
    const henka_script_state_write_context* data = context;
    return fwrite(data->bytes, 1U, data->size, file) == data->size
        ? HENKA_SUCCESS : HENKA_ERROR_ASSET_SOURCE;
}

#define HENKA_WEATHER_CHECKPOINT_FIXED_BYTES (4U+64U+8U+8U+4U+4U+4U)
static henka_result henka_weather_checkpoint_validate(const henka_script_weather_checkpoint* value)
{
    if(!value||!memchr(value->relative_path,0,sizeof(value->relative_path)))return HENKA_ERROR_INVALID_ARGUMENT;
    if(!value->relative_path[0])
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(value->sha256[64]!='\0'||!value->ticks_per_second||!value->sub_tick_denominator||
        value->sub_tick_numerator>=value->sub_tick_denominator)return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<64U;++i)
        if(!((value->sha256[i]>='0'&&value->sha256[i]<='9')||
             (value->sha256[i]>='A'&&value->sha256[i]<='F')))return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_persistence_is_canonical_relative_path(value->relative_path)?
        HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
}
henka_result henka_script_state_store_get_weather_checkpoint(
    const henka_script_state_store* store,henka_script_weather_checkpoint* out)
{
    if(!store||!out)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=store->weather;
    return HENKA_SUCCESS;
}
henka_result henka_script_state_store_set_weather_checkpoint(
    henka_script_state_store* store,const henka_script_weather_checkpoint* value)
{
    if(!store)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!value) {store->weather=(henka_script_weather_checkpoint){0};return HENKA_SUCCESS;}
    henka_result r=henka_weather_checkpoint_validate(value);
    if(r==HENKA_SUCCESS&&state_store_has_host_values(store))r=HENKA_ERROR_INVALID_ARGUMENT;
    if(r==HENKA_SUCCESS)store->weather=*value;
    return r;
}

static bool henka_weather_checkpoint_retained(const henka_script_state_store* previous,
    const henka_script_state_store* next)
{
    const henka_script_weather_checkpoint* a=&previous->weather;
    const henka_script_weather_checkpoint* b=&next->weather;
    return !a->relative_path[0]||(strcmp(a->relative_path,b->relative_path)==0&&
        strcmp(a->sha256,b->sha256)==0&&a->initial_tick==b->initial_tick&&
        a->ticks_per_second==b->ticks_per_second&&a->sub_tick_denominator==b->sub_tick_denominator);
}

/* HKS1 payload authority, shared by editor sidecars and restart checkpoints. */
static henka_result henka_script_state_encode(
    const henka_script_state_store* store,unsigned char* buffer,size_t capacity,size_t* out_size,bool allow_host_values,bool allow_weather)
{
    size_t size;
    if (!store || store->count>HENKA_SCRIPT_STATE_MAX_VALUES ||
        !henka_script_state_size_for_count((uint32_t)store->count,&size) || size>capacity)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_script_state_write_u32(buffer,HENKA_SCRIPT_STATE_MAGIC);
    const bool host_time=henka_script_state_store_get_host_time_count(store)!=0U;
    const bool host_float64=henka_script_state_store_get_host_float64_count(store)!=0U;
    if((host_time||host_float64)&&!allow_host_values)return HENKA_ERROR_INVALID_ARGUMENT;
    const bool weather=store->weather.relative_path[0]!=0;
    if(weather&&(!allow_weather||host_time||host_float64))return HENKA_ERROR_INVALID_ARGUMENT;
    size_t path_length=0U;
    if(weather)
    {
        henka_result r=henka_weather_checkpoint_validate(&store->weather);
        if(r!=HENKA_SUCCESS)return r;
        path_length=strlen(store->weather.relative_path);
        if(HENKA_WEATHER_CHECKPOINT_FIXED_BYTES+path_length>capacity-size)return HENKA_ERROR_LIMIT;
    }
    const uint32_t version=weather?HENKA_SCRIPT_STATE_WEATHER_FORMAT_VERSION:host_float64?HENKA_SCRIPT_STATE_HOST_FLOAT64_FORMAT_VERSION:
        host_time?HENKA_SCRIPT_STATE_HOST_TIME_FORMAT_VERSION:HENKA_SCRIPT_STATE_FORMAT_VERSION;
    henka_script_state_write_u32(buffer+4U,version);
    henka_script_state_write_u32(buffer+8U,(uint32_t)store->count);
    henka_script_state_write_u32(buffer+12U,0U);
    for (size_t index=0U;index<store->count;++index)
    {
        if (!henka_script_state_identity_is_valid(store->entries[index].identity) ||
            !store->entries[index].key || !henka_script_state_value_is_valid(store->entries[index].value))
            return HENKA_ERROR_INVALID_ARGUMENT;
        henka_script_state_encode_entry(buffer+HENKA_SCRIPT_STATE_HEADER_BYTES+
            index*HENKA_SCRIPT_STATE_RECORD_BYTES,&store->entries[index]);
    }
    if(weather)
    {
        unsigned char* suffix=buffer+size;
        henka_script_state_write_u32(suffix,(uint32_t)path_length);
        memcpy(suffix+4U,store->weather.sha256,64U);
        henka_script_state_write_u64(suffix+68U,store->weather.initial_tick);
        henka_script_state_write_u64(suffix+76U,store->weather.tick);
        henka_script_state_write_u32(suffix+84U,store->weather.ticks_per_second);
        henka_script_state_write_u32(suffix+88U,store->weather.sub_tick_numerator);
        henka_script_state_write_u32(suffix+92U,store->weather.sub_tick_denominator);
        memcpy(suffix+HENKA_WEATHER_CHECKPOINT_FIXED_BYTES,store->weather.relative_path,path_length);
        size+=HENKA_WEATHER_CHECKPOINT_FIXED_BYTES+path_length;
    }
    *out_size=size;
    return HENKA_SUCCESS;
}

static henka_result henka_script_state_decode(
    henka_script_state_store* store,const unsigned char* buffer,size_t size,bool allow_host_values,bool allow_weather)
{
    size_t expected;
    if(size<HENKA_SCRIPT_STATE_HEADER_BYTES)return HENKA_ERROR_INVALID_ARGUMENT;
    const uint32_t version=henka_script_state_read_u32(buffer+4U);
    const bool weather=version==HENKA_SCRIPT_STATE_WEATHER_FORMAT_VERSION;
    const bool host_time=version==HENKA_SCRIPT_STATE_HOST_TIME_FORMAT_VERSION;
    const bool host_float64=version==HENKA_SCRIPT_STATE_HOST_FLOAT64_FORMAT_VERSION;
    const henka_script_state_value_type max_type=host_float64?HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64:
        host_time?HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS:HENKA_SCRIPT_STATE_VALUE_VEC3;
    if(henka_script_state_read_u32(buffer)!=HENKA_SCRIPT_STATE_MAGIC ||
        (version!=HENKA_SCRIPT_STATE_FORMAT_VERSION && !(weather&&allow_weather) && ((!host_time&&!host_float64)||!allow_host_values)) ||
        henka_script_state_read_u32(buffer+12U)!=0U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const uint32_t count=henka_script_state_read_u32(buffer+8U);
    if (!henka_script_state_size_for_count(count,&expected) || expected>size ||
        (!weather&&expected!=size) || (weather&&size-expected<HENKA_WEATHER_CHECKPOINT_FIXED_BYTES+1U))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_script_state_store* candidate=NULL;
    henka_result result=henka_script_state_store_create(&candidate);
    if (result!=HENKA_SUCCESS) return result;
    size_t position=HENKA_SCRIPT_STATE_HEADER_BYTES;
    for (size_t index=0U;index<(size_t)count;++index)
    {
        henka_script_state_entry entry;
        if (!henka_script_state_decode_entry(buffer+position,max_type,&entry) ||
            henka_script_state_find_index(candidate,entry.identity,entry.key)!=SIZE_MAX)
        { result=HENKA_ERROR_INVALID_ARGUMENT; break; }
        result=henka_script_state_store_set(candidate,entry.identity,entry.key,entry.value);
        if (result!=HENKA_SUCCESS) break;
        position+=HENKA_SCRIPT_STATE_RECORD_BYTES;
    }
    if(result==HENKA_SUCCESS &&
        (host_float64!=(henka_script_state_store_get_host_float64_count(candidate)!=0U) ||
         (!host_float64 && host_time!=(henka_script_state_store_get_host_time_count(candidate)!=0U))))
        result=HENKA_ERROR_INVALID_ARGUMENT;
    if(result==HENKA_SUCCESS&&weather)
    {
        const unsigned char* suffix=buffer+expected;
        const uint32_t length=henka_script_state_read_u32(suffix);
        henka_script_weather_checkpoint value={0};
        if(!length||length>=sizeof(value.relative_path)||size-expected-HENKA_WEATHER_CHECKPOINT_FIXED_BYTES!=length||
            memchr(suffix+HENKA_WEATHER_CHECKPOINT_FIXED_BYTES,0,length))
            result=HENKA_ERROR_INVALID_ARGUMENT;
        else
        {
            memcpy(value.relative_path,suffix+HENKA_WEATHER_CHECKPOINT_FIXED_BYTES,length);
            memcpy(value.sha256,suffix+4U,64U);
            value.initial_tick=henka_script_state_read_u64(suffix+68U);
            value.tick=henka_script_state_read_u64(suffix+76U);
            value.ticks_per_second=henka_script_state_read_u32(suffix+84U);
            value.sub_tick_numerator=henka_script_state_read_u32(suffix+88U);
            value.sub_tick_denominator=henka_script_state_read_u32(suffix+92U);
            result=henka_script_state_store_set_weather_checkpoint(candidate,&value);
        }
    }
    if (result==HENKA_SUCCESS && store) *store=*candidate;
    henka_script_state_store_destroy(candidate);
    return result;
}

henka_result henka_script_state_store_save_file(
    const henka_script_state_store* store,const char* project_root,const char* relative_path)
{
    unsigned char buffer[HENKA_SCRIPT_STATE_MAX_FILE_BYTES];
    char* path=NULL;
    size_t size=0U;
    if (!store) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=henka_script_state_resolve_path(project_root,relative_path,&path);
    if (result==HENKA_SUCCESS) result=henka_script_state_encode(store,buffer,sizeof(buffer),&size,false,false);
    if (result==HENKA_SUCCESS)
    {
        const henka_script_state_write_context data={buffer,size};
        result=henka_persistence_write_atomic_stream(path,henka_script_state_write_stream,&data);
    }
    henka_free(path);
    return result;
}

henka_result henka_script_state_store_load_file(
    henka_script_state_store* store,
    const char* project_root,
    const char* relative_path)
{
    unsigned char buffer[HENKA_SCRIPT_STATE_MAX_FILE_BYTES];
    char* path = NULL;
    FILE* file = NULL;
    long file_size;
    size_t size;
    henka_result result;
    if (store == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_script_state_resolve_path(project_root, relative_path, &path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(path);
        return result;
    }
#ifdef _WIN32
    if (fopen_s(&file, path, "rb") != 0)
    {
        file = NULL;
    }
#else
    file = fopen(path, "rb");
#endif
    henka_free(path);
    if (file == NULL || fseek(file, 0L, SEEK_END) != 0)
    {
        if (file != NULL)
        {
            (void)fclose(file);
        }
        return HENKA_ERROR_UNKNOWN;
    }
    file_size = ftell(file);
    if (file_size < 0L || (unsigned long)file_size > HENKA_SCRIPT_STATE_MAX_FILE_BYTES)
    {
        (void)fclose(file);
        return HENKA_ERROR_LIMIT;
    }
    size = (size_t)file_size;
    if (fseek(file, 0L, SEEK_SET) != 0 ||
        (size > 0U && fread(buffer, 1U, size, file) != size))
    {
        (void)fclose(file);
        return HENKA_ERROR_UNKNOWN;
    }
    if (fclose(file) != 0)
    {
        return HENKA_ERROR_UNKNOWN;
    }
    return henka_script_state_decode(store,buffer,size,false,false);
}

/* HCP1 envelope: exact identity and one existing HKS1 payload, never flags
 * or a separate campaign store. Lengths and body checksum are validated. */
#define HENKA_CHECKPOINT_MAGIC UINT32_C(0x31504348)
#define HENKA_CHECKPOINT_VERSION UINT32_C(1)
#define HENKA_CHECKPOINT_HEADER_BYTES 24U
#define HENKA_CHECKPOINT_PROJECT_ID_BYTES 64U
#define HENKA_CHECKPOINT_SCENE_PATH_BYTES 511U

/* Accidental corruption detection, not authentication or anti-tamper security. */
static uint32_t henka_checkpoint_crc_update(uint32_t crc,const unsigned char* bytes,size_t size)
{
    for (size_t i=0U;i<size;++i)
    {
        crc^=bytes[i];
        for (unsigned bit=0U;bit<8U;++bit)
            crc=(crc>>1U)^((crc&1U) ? UINT32_C(0xedb88320) : 0U);
    }
    return crc;
}

static uint32_t henka_checkpoint_crc32(const unsigned char* bytes,size_t size)
{
    return ~henka_checkpoint_crc_update(UINT32_MAX,bytes,size);
}

static henka_result henka_checkpoint_project_identity(const char* project,size_t* size)
{
    if (!project) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t length=strlen(project);
    if (!length || length>HENKA_CHECKPOINT_PROJECT_ID_BYTES) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<length;++i)
        if (!((project[i]>='a' && project[i]<='z') || (project[i]>='0' && project[i]<='9') ||
              project[i]=='-' || project[i]=='_'))
            return HENKA_ERROR_INVALID_ARGUMENT;
    *size=length;
    return HENKA_SUCCESS;
}

static henka_result henka_checkpoint_scene_identity(const char* scene,size_t* size)
{
    if (!scene) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t length=strlen(scene);
    if (!length || length>HENKA_CHECKPOINT_SCENE_PATH_BYTES) return HENKA_ERROR_INVALID_ARGUMENT;
    char* canonical=NULL;
    henka_result result=henka_path_resolve_confined(NULL,scene,&canonical);
    if (result==HENKA_SUCCESS && strcmp(canonical,scene)!=0) result=HENKA_ERROR_INVALID_ARGUMENT;
    henka_free(canonical);
    if (result==HENKA_SUCCESS) *size=length;
    return result;
}

static henka_result henka_checkpoint_identity(const char* project,const char* scene,
    size_t* project_size,size_t* scene_size)
{
    const henka_result result=henka_checkpoint_project_identity(project,project_size);
    return result==HENKA_SUCCESS ? henka_checkpoint_scene_identity(scene,scene_size) : result;
}

static henka_result henka_checkpoint_open_read(const char* path,FILE** out_file)
{
    *out_file=NULL;
#ifdef _WIN32
    const errno_t error=fopen_s(out_file,path,"rb");
    if (error!=0) return error==ENOENT ? HENKA_SUCCESS : HENKA_ERROR_PLATFORM;
#else
    *out_file=fopen(path,"rb");
    if (!*out_file) return errno==ENOENT ? HENKA_SUCCESS : HENKA_ERROR_PLATFORM;
#endif
    return *out_file ? HENKA_SUCCESS : HENKA_ERROR_PLATFORM;
}

static henka_result henka_checkpoint_read(const char* path,unsigned char* buffer,
    size_t capacity,size_t* out_size,bool* present)
{
    FILE* file=NULL;
    *present=false;
    henka_result result=henka_checkpoint_open_read(path,&file);
    if (result!=HENKA_SUCCESS || !file) return result;
    const size_t size=fread(buffer,1U,capacity,file);
    const int extra=fgetc(file);
    result=ferror(file) ? HENKA_ERROR_PLATFORM :
        extra!=EOF ? HENKA_ERROR_LIMIT : HENKA_SUCCESS;
    if (fclose(file)!=0) result=HENKA_ERROR_PLATFORM;
    if (result==HENKA_SUCCESS) { *out_size=size; *present=true; }
    return result;
}

static henka_result henka_checkpoint_decode(henka_script_state_store* store,
    const unsigned char* buffer,size_t size,const char* project,size_t p,const char* scene,size_t n)
{
    const size_t offset=HENKA_CHECKPOINT_HEADER_BYTES+p+n;
    if (size<offset || henka_script_state_read_u32(buffer)!=HENKA_CHECKPOINT_MAGIC ||
        henka_script_state_read_u32(buffer+4U)!=HENKA_CHECKPOINT_VERSION ||
        henka_script_state_read_u32(buffer+8U)!=(uint32_t)p ||
        henka_script_state_read_u32(buffer+12U)!=(uint32_t)n ||
        henka_script_state_read_u32(buffer+16U)!=(uint32_t)(size-offset) ||
        henka_script_state_read_u32(buffer+20U)!=henka_checkpoint_crc32(
            buffer+HENKA_CHECKPOINT_HEADER_BYTES,size-HENKA_CHECKPOINT_HEADER_BYTES) ||
        memcmp(buffer+HENKA_CHECKPOINT_HEADER_BYTES,project,p)!=0 ||
        memcmp(buffer+HENKA_CHECKPOINT_HEADER_BYTES+p,scene,n)!=0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_script_state_decode(store,buffer+offset,size-offset,false,true);
}

static henka_result henka_checkpoint_path(const char* root,const char* slot,char** out_path)
{
    char relative[HENKA_PERSISTENCE_SLOT_PATH_CAPACITY];
    henka_result result=henka_persistence_slot_relative_path(slot,relative);
    if (result==HENKA_SUCCESS) result=henka_path_resolve_confined_file(root,relative,true,out_path);
    return result;
}

henka_result henka_script_state_checkpoint_load(
    henka_script_state_store* store,const char* root,const char* slot,
    const char* project,const char* scene,bool* out_present)
{
    if (!out_present) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_present=false;
    if (!store) return HENKA_ERROR_INVALID_ARGUMENT;
    unsigned char buffer[HENKA_SCRIPT_STATE_MAX_FILE_BYTES];
    size_t p=0U,n=0U,size=0U;
    bool present=false;
    char* path=NULL;
    henka_result result=henka_checkpoint_identity(project,scene,&p,&n);
    if (result==HENKA_SUCCESS) result=henka_checkpoint_path(root,slot,&path);
    if (result==HENKA_SUCCESS) result=henka_checkpoint_read(path,buffer,sizeof(buffer),&size,&present);
    if (result==HENKA_SUCCESS && present) result=henka_checkpoint_decode(store,buffer,size,project,p,scene,n);
    if (result==HENKA_SUCCESS) *out_present=present;
    henka_free(path);
    return result;
}

henka_result henka_script_state_checkpoint_save(
    const henka_script_state_store* store,const char* root,const char* slot,
    const char* project,const char* scene)
{
    if (!store) return HENKA_ERROR_INVALID_ARGUMENT;
    unsigned char buffer[HENKA_SCRIPT_STATE_MAX_FILE_BYTES];
    size_t p=0U,n=0U,size=0U;
    bool present=false;
    char* path=NULL;
    henka_result result=henka_checkpoint_identity(project,scene,&p,&n);
    if (result==HENKA_SUCCESS) result=henka_checkpoint_path(root,slot,&path);
    if (result==HENKA_SUCCESS) result=henka_checkpoint_read(path,buffer,sizeof(buffer),&size,&present);
    /* Verify the existing file before replacing it, including all HKS1 records.
     * A caller's identity cannot clobber another project's or scene's slot. */
    henka_script_state_store* previous=NULL;
    if(result==HENKA_SUCCESS&&present)result=henka_script_state_store_create(&previous);
    if(result==HENKA_SUCCESS&&present)result=henka_checkpoint_decode(previous,buffer,size,project,p,scene,n);
    if(result==HENKA_SUCCESS&&present&&!henka_weather_checkpoint_retained(previous,store))
        result=HENKA_ERROR_INVALID_STATE;
    henka_script_state_store_destroy(previous);
    if (result==HENKA_SUCCESS)
    {
        const size_t offset=HENKA_CHECKPOINT_HEADER_BYTES+p+n;
        result=henka_script_state_encode(store,buffer+offset,sizeof(buffer)-offset,&size,false,true);
        if (result==HENKA_SUCCESS)
        {
            henka_script_state_write_u32(buffer,HENKA_CHECKPOINT_MAGIC);
            henka_script_state_write_u32(buffer+4U,HENKA_CHECKPOINT_VERSION);
            henka_script_state_write_u32(buffer+8U,(uint32_t)p);
            henka_script_state_write_u32(buffer+12U,(uint32_t)n);
            henka_script_state_write_u32(buffer+16U,(uint32_t)size);
            memcpy(buffer+HENKA_CHECKPOINT_HEADER_BYTES,project,p);
            memcpy(buffer+HENKA_CHECKPOINT_HEADER_BYTES+p,scene,n);
            henka_script_state_write_u32(buffer+20U,henka_checkpoint_crc32(
                buffer+HENKA_CHECKPOINT_HEADER_BYTES,p+n+size));
            const henka_script_state_write_context data={buffer,offset+size};
            result=present ? henka_persistence_write_atomic_stream(path,henka_script_state_write_stream,&data) :
                henka_persistence_write_atomic_stream_new(path,henka_script_state_write_stream,&data);
        }
    }
    henka_free(path);
    return result;
}

/* HCP2 retains the one HKS1 codec, using an ordered scene-keyed envelope. */
#define HENKA_PROGRESS_MAGIC UINT32_C(0x32504348)
#define HENKA_PROGRESS_VERSION UINT32_C(2)
#define HENKA_PROGRESS_PROJECT_MAGIC UINT32_C(0x33504348)
#define HENKA_PROGRESS_PROJECT_VERSION UINT32_C(3)
#define HENKA_PROGRESS_HEADER_BYTES 32U
#define HENKA_PROGRESS_ENTRY_HEADER_BYTES 8U

static int henka_progress_state_entry_compare(const void* a,const void* b)
{
    const henka_script_state_entry* left=a;
    const henka_script_state_entry* right=b;
    if (left->identity.entity_id!=right->identity.entity_id)
        return left->identity.entity_id<right->identity.entity_id ? -1 : 1;
    if (left->identity.behavior_id!=right->identity.behavior_id)
        return left->identity.behavior_id<right->identity.behavior_id ? -1 : 1;
    return left->key==right->key ? 0 : left->key<right->key ? -1 : 1;
}

typedef struct henka_script_progress_scene
{
    char path[HENKA_CHECKPOINT_SCENE_PATH_BYTES+1U];
    henka_script_state_store* store;
} henka_script_progress_scene;

struct henka_script_progress
{
    size_t limit,count,capacity,active;
    henka_script_progress_scene* scenes;
    henka_script_state_store* project_store;
    bool project_scope_allowed;
};

henka_result henka_script_progress_create(size_t limit,henka_script_progress** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if (!limit || limit>UINT32_MAX || limit>SIZE_MAX/sizeof(henka_script_progress_scene))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_script_progress* progress=henka_calloc(1U,sizeof(*progress));
    if (!progress) return HENKA_ERROR_OUT_OF_MEMORY;
    progress->limit=limit; progress->active=SIZE_MAX;
    *out=progress;
    return HENKA_SUCCESS;
}

static void henka_progress_clear(henka_script_progress* progress)
{
    for (size_t i=0U;i<progress->count;++i)
        henka_script_state_store_destroy(progress->scenes[i].store);
    henka_free(progress->scenes);
    progress->scenes=NULL; progress->count=0U; progress->capacity=0U; progress->active=SIZE_MAX;
    henka_script_state_store_destroy(progress->project_store);progress->project_store=NULL;
}

void henka_script_progress_destroy(henka_script_progress* progress)
{
    if (!progress) return;
    henka_progress_clear(progress);
    henka_free(progress);
}

size_t henka_script_progress_get_scene_count(const henka_script_progress* progress)
{
    return progress ? progress->count : 0U;
}

const char* henka_script_progress_get_scene_at(const henka_script_progress* progress,size_t index)
{
    return progress && index<progress->count ? progress->scenes[index].path : NULL;
}

const char* henka_script_progress_get_active_scene(const henka_script_progress* progress)
{
    return progress ? henka_script_progress_get_scene_at(progress,progress->active) : NULL;
}

/* Exact canonical keys are used for retrieval. Windows case aliases cannot
 * become two independent scene snapshots, even though their spelling differs.
 * Physical filesystem aliases require the caller's authoritative catalog. */
static henka_result henka_progress_path_alias(const char* a,const char* b,bool* alias)
{
#ifdef _WIN32
    wchar_t left[HENKA_CHECKPOINT_SCENE_PATH_BYTES+1U],right[HENKA_CHECKPOINT_SCENE_PATH_BYTES+1U];
    if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,a,-1,left,HENKA_CHECKPOINT_SCENE_PATH_BYTES+1U) ||
        !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,b,-1,right,HENKA_CHECKPOINT_SCENE_PATH_BYTES+1U))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const int result=CompareStringOrdinal(left,-1,right,-1,TRUE);
    if (!result) return HENKA_ERROR_PLATFORM;
    *alias=result==CSTR_EQUAL;
#else
    *alias=!strcmp(a,b);
#endif
    return HENKA_SUCCESS;
}

static henka_result henka_progress_validate_scene(const char* scene,size_t* length)
{
    henka_result result=henka_checkpoint_scene_identity(scene,length);
    bool self_alias=false;
    if (result==HENKA_SUCCESS) result=henka_progress_path_alias(scene,scene,&self_alias);
    return result;
}

/* Find exact path and sorted insertion location; reject a different alias.
 * No change to collection on error. */
static henka_result henka_progress_find(const henka_script_progress* progress,const char* scene,
    size_t* index,bool* found)
{
    *index=progress->count; *found=false;
    for (size_t i=0U;i<progress->count;++i)
    {
        const int cmp=strcmp(progress->scenes[i].path,scene);
        if (!cmp) { *index=i; *found=true; return HENKA_SUCCESS; }
        if (cmp>0 && *index==progress->count) *index=i;
        bool alias=false;
        const henka_result result=henka_progress_path_alias(progress->scenes[i].path,scene,&alias);
        if (result!=HENKA_SUCCESS) return result;
        if (alias) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

/* Takes ownership only on success. The caller has already validated path
 * and constructed an independent store. */
static henka_result henka_progress_insert_owned(henka_script_progress* progress,const char* scene,
    henka_script_state_store* store,bool replace)
{
    size_t index; bool found;
    henka_result result=henka_progress_find(progress,scene,&index,&found);
    if (result!=HENKA_SUCCESS) return result;
    if (found)
    {
        if (!replace) return HENKA_ERROR_INVALID_ARGUMENT;
        henka_script_state_store_destroy(progress->scenes[index].store);
        progress->scenes[index].store=store;
        return HENKA_SUCCESS;
    }
    if (progress->count>=progress->limit) return HENKA_ERROR_LIMIT;
    if (progress->count==progress->capacity)
    {
        size_t capacity=progress->capacity ? progress->capacity : 1U;
        if (capacity>progress->limit/2U) capacity=progress->limit;
        else capacity*=2U;
        henka_script_progress_scene* entries=henka_realloc(progress->scenes,capacity*sizeof(*entries));
        if (!entries) return HENKA_ERROR_OUT_OF_MEMORY;
        progress->scenes=entries; progress->capacity=capacity;
    }
    memmove(progress->scenes+index+1U,progress->scenes+index,
        (progress->count-index)*sizeof(*progress->scenes));
    memcpy(progress->scenes[index].path,scene,strlen(scene)+1U);
    progress->scenes[index].store=store;
    ++progress->count;
    if (progress->active!=SIZE_MAX && progress->active>=index) ++progress->active;
    return HENKA_SUCCESS;
}

henka_result henka_script_progress_put_scene(henka_script_progress* progress,const char* scene,
    const henka_script_state_store* store)
{
    if (!progress || !store || state_store_has_host_values(store)) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t length=0U;
    henka_result result=henka_progress_validate_scene(scene,&length);
    char stable_scene[HENKA_CHECKPOINT_SCENE_PATH_BYTES+1U];
    if (result==HENKA_SUCCESS) memcpy(stable_scene,scene,length+1U);
    henka_script_state_store* candidate=NULL;
    if (result==HENKA_SUCCESS) result=henka_script_state_store_clone(store,&candidate);
    if (result==HENKA_SUCCESS) result=henka_progress_insert_owned(progress,stable_scene,candidate,true);
    if (result!=HENKA_SUCCESS) henka_script_state_store_destroy(candidate);
    return result;
}

henka_result henka_script_progress_replace_existing_scene(henka_script_progress* progress,
    const char* scene,const henka_script_state_store* store)
{
    if (!progress || !scene || !store || state_store_has_host_values(store)) return HENKA_ERROR_INVALID_ARGUMENT;
    /* Only an exact already-validated key is accepted. Do not normalize or
     * allocate during the post-retirement commit. */
    for (size_t i=0U;i<progress->count;++i)
        if (!strcmp(progress->scenes[i].path,scene))
            return henka_script_state_store_commit_candidate(progress->scenes[i].store,store);
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_script_progress_set_active_scene(henka_script_progress* progress,const char* scene)
{
    if (!progress || !scene) return HENKA_ERROR_INVALID_ARGUMENT;
    /* Exact existing validated key only; no allocation at transition commit. */
    for (size_t i=0U;i<progress->count;++i)
        if (!strcmp(progress->scenes[i].path,scene))
        { progress->active=i;return HENKA_SUCCESS; }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_script_progress_clone_scene(const henka_script_progress* progress,const char* scene,
    henka_script_state_store** out,bool* present)
{
    if (!present) return HENKA_ERROR_INVALID_ARGUMENT;
    *present=false;
    if (!progress || !out || *out) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t length=0U,index=0U; bool found=false;
    henka_result result=henka_progress_validate_scene(scene,&length);
    if (result==HENKA_SUCCESS) result=henka_progress_find(progress,scene,&index,&found);
    if (result==HENKA_SUCCESS && found) result=henka_script_state_store_clone(progress->scenes[index].store,out);
    if (result==HENKA_SUCCESS) *present=found;
    return result;
}

henka_result henka_script_progress_enable_project_state(henka_script_progress* progress)
{
    if (!progress) return HENKA_ERROR_INVALID_ARGUMENT;
    progress->project_scope_allowed=true;
    return HENKA_SUCCESS;
}

henka_result henka_script_progress_put_project_state(henka_script_progress* progress,
    const henka_script_state_store* store)
{
    if (!progress || !store || store->weather.relative_path[0]) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!progress->project_scope_allowed) return HENKA_ERROR_INVALID_STATE;
    henka_script_state_store* candidate=NULL;
    const henka_result result=henka_script_state_store_clone(store,&candidate);
    if (result==HENKA_SUCCESS)
    {
        henka_script_state_store_destroy(progress->project_store);
        progress->project_store=candidate;
    }
    return result;
}

henka_result henka_script_progress_replace_existing_project_state(henka_script_progress* progress,
    const henka_script_state_store* store)
{
    if (!progress || !store || store->weather.relative_path[0]) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!progress->project_scope_allowed || !progress->project_store) return HENKA_ERROR_INVALID_STATE;
    return henka_script_state_store_commit_candidate(progress->project_store,store);
}

henka_result henka_script_progress_clone_project_state(const henka_script_progress* progress,
    henka_script_state_store** out,bool* present)
{
    if (!present) return HENKA_ERROR_INVALID_ARGUMENT;
    *present=false;
    if (!progress || !out || *out) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!progress->project_scope_allowed) return HENKA_ERROR_INVALID_STATE;
    if (!progress->project_store) return HENKA_SUCCESS;
    const henka_result result=henka_script_state_store_clone(progress->project_store,out);
    if (result==HENKA_SUCCESS) *present=true;
    return result;
}

typedef struct henka_progress_stream
{
    FILE* file;
    uint64_t remaining_or_written;
    uint32_t crc;
} henka_progress_stream;

static henka_result henka_progress_read_body(henka_progress_stream* stream,unsigned char* bytes,size_t count)
{
    if ((uint64_t)count>stream->remaining_or_written) return HENKA_ERROR_INVALID_ARGUMENT;
    if (fread(bytes,1U,count,stream->file)!=count)
        return ferror(stream->file) ? HENKA_ERROR_PLATFORM : HENKA_ERROR_INVALID_ARGUMENT;
    stream->remaining_or_written-=(uint64_t)count;
    stream->crc=henka_checkpoint_crc_update(stream->crc,bytes,count);
    return HENKA_SUCCESS;
}

static henka_result henka_progress_write_body(henka_progress_stream* stream,const unsigned char* bytes,size_t count)
{
    if ((uint64_t)count>UINT64_MAX-stream->remaining_or_written) return HENKA_ERROR_LIMIT;
    if (fwrite(bytes,1U,count,stream->file)!=count) return HENKA_ERROR_ASSET_SOURCE;
    stream->remaining_or_written+=(uint64_t)count;
    stream->crc=henka_checkpoint_crc_update(stream->crc,bytes,count);
    return HENKA_SUCCESS;
}

/* A single canonical HKS payload decoder for named scene and explicit
 * project domains. No scene key can be reinterpreted as project State. */
static henka_result henka_progress_decode_store(const unsigned char* payload,size_t length,
    bool allow_host_values,henka_script_state_store** out)
{
    henka_script_state_store* store=NULL;
    henka_result result=henka_script_state_store_create(&store);
    if (result==HENKA_SUCCESS) result=henka_script_state_decode(store,payload,length,allow_host_values,!allow_host_values);
    for (size_t j=1U;result==HENKA_SUCCESS && j<store->count;++j)
        if (henka_progress_state_entry_compare(&store->entries[j-1U],&store->entries[j])>=0)
            result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS) *out=store;
    else henka_script_state_store_destroy(store);
    return result;
}

/* Header layout: magic/version/project length/active length/count/body byte
 * length (u64)/CRC32. Body path and HKS1 records are streamed independently. */
static henka_result henka_progress_decode_envelope(FILE* file,const unsigned char first[4],
    const char* project,size_t project_length,henka_script_progress* candidate,bool global)
{
    unsigned char header[HENKA_PROGRESS_HEADER_BYTES];
    memcpy(header,first,4U);
    if (fread(header+4U,1U,sizeof(header)-4U,file)!=sizeof(header)-4U)
        return ferror(file) ? HENKA_ERROR_PLATFORM : HENKA_ERROR_INVALID_ARGUMENT;
    const uint32_t active_length=henka_script_state_read_u32(header+12U);
    const uint32_t count=henka_script_state_read_u32(header+16U);
    const uint64_t body_length=henka_script_state_read_u64(header+20U);
    const uint32_t crc=henka_script_state_read_u32(header+28U);
    if (global && !candidate->project_scope_allowed) return HENKA_ERROR_INVALID_STATE;
    if (henka_script_state_read_u32(header+4U)!=(global?HENKA_PROGRESS_PROJECT_VERSION:HENKA_PROGRESS_VERSION) ||
        henka_script_state_read_u32(header+8U)!=(uint32_t)project_length ||
        !active_length || active_length>HENKA_CHECKPOINT_SCENE_PATH_BYTES ||
        !count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (count>candidate->limit) return HENKA_ERROR_LIMIT;
    /* Reject impossible declared lengths without allocating by the header. */
    const uint64_t fixed=(uint64_t)project_length+active_length;
    const uint64_t min_entry=HENKA_PROGRESS_ENTRY_HEADER_BYTES+1U+HENKA_SCRIPT_STATE_HEADER_BYTES;
    const uint64_t max_entry=HENKA_PROGRESS_ENTRY_HEADER_BYTES+HENKA_CHECKPOINT_SCENE_PATH_BYTES+
        HENKA_SCRIPT_STATE_MAX_FILE_BYTES;
    const uint64_t global_min=global?4U+HENKA_SCRIPT_STATE_HEADER_BYTES:0U;
    const uint64_t global_max=global?4U+HENKA_SCRIPT_STATE_MAX_FILE_BYTES:0U;
    if (body_length<fixed+global_min+(uint64_t)count*min_entry ||
        body_length>fixed+global_max+(uint64_t)count*max_entry)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_progress_stream stream={file,body_length,UINT32_MAX};
    unsigned char identity[HENKA_CHECKPOINT_PROJECT_ID_BYTES];
    char active[HENKA_CHECKPOINT_SCENE_PATH_BYTES+1U];
    henka_result result=henka_progress_read_body(&stream,identity,project_length);
    if (result==HENKA_SUCCESS && memcmp(identity,project,project_length)!=0) result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS) result=henka_progress_read_body(&stream,(unsigned char*)active,active_length);
    size_t checked_length=0U;
    if (result==HENKA_SUCCESS)
    {
        active[active_length]='\0';
        result=henka_progress_validate_scene(active,&checked_length);
        if (result==HENKA_SUCCESS && checked_length!=active_length) result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    unsigned char payload[HENKA_SCRIPT_STATE_MAX_FILE_BYTES];
    if (global && result==HENKA_SUCCESS)
    {
        unsigned char length[4];
        result=henka_progress_read_body(&stream,length,sizeof(length));
        if (result==HENKA_SUCCESS)
        {
            const uint32_t size=henka_script_state_read_u32(length);
            if (size<HENKA_SCRIPT_STATE_HEADER_BYTES || size>sizeof(payload)) result=HENKA_ERROR_INVALID_ARGUMENT;
            else result=henka_progress_read_body(&stream,payload,size);
            if (result==HENKA_SUCCESS) result=henka_progress_decode_store(payload,size,true,&candidate->project_store);
        }
    }
    char scene[HENKA_CHECKPOINT_SCENE_PATH_BYTES+1U];
    for (uint32_t i=0U;i<count && result==HENKA_SUCCESS;++i)
    {
        unsigned char entry[HENKA_PROGRESS_ENTRY_HEADER_BYTES];
        result=henka_progress_read_body(&stream,entry,sizeof(entry));
        if (result!=HENKA_SUCCESS) break;
        const uint32_t path_length=henka_script_state_read_u32(entry);
        const uint32_t payload_length=henka_script_state_read_u32(entry+4U);
        if (!path_length || path_length>HENKA_CHECKPOINT_SCENE_PATH_BYTES ||
            payload_length<HENKA_SCRIPT_STATE_HEADER_BYTES || payload_length>sizeof(payload))
        { result=HENKA_ERROR_INVALID_ARGUMENT; break; }
        result=henka_progress_read_body(&stream,(unsigned char*)scene,path_length);
        if (result!=HENKA_SUCCESS) break;
        scene[path_length]='\0';
        result=henka_progress_validate_scene(scene,&checked_length);
        if (result==HENKA_SUCCESS && (checked_length!=path_length ||
            (i && strcmp(candidate->scenes[i-1U].path,scene)>=0))) result=HENKA_ERROR_INVALID_ARGUMENT;
        if (result==HENKA_SUCCESS) result=henka_progress_read_body(&stream,payload,payload_length);
        henka_script_state_store* store=NULL;
        if (result==HENKA_SUCCESS) result=henka_progress_decode_store(payload,payload_length,false,&store);
        if (result==HENKA_SUCCESS) result=henka_progress_insert_owned(candidate,scene,store,false);
        if (result!=HENKA_SUCCESS) henka_script_state_store_destroy(store);
    }
    if (result==HENKA_SUCCESS)
    {
        const int extra=fgetc(file);
        if (ferror(file)) result=HENKA_ERROR_PLATFORM;
        else if (extra!=EOF || stream.remaining_or_written!=0U || (~stream.crc)!=crc)
            result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result==HENKA_SUCCESS) result=henka_script_progress_set_active_scene(candidate,active);
    return result;
}

static henka_result henka_progress_decode_v1(FILE* file,const unsigned char first[4],
    const char* project,size_t p,const char* legacy,size_t n,henka_script_progress* candidate)
{
    if (!legacy) return HENKA_ERROR_INVALID_ARGUMENT;
    unsigned char bytes[HENKA_SCRIPT_STATE_MAX_FILE_BYTES];
    memcpy(bytes,first,4U);
    const size_t size=4U+fread(bytes+4U,1U,sizeof(bytes)-4U,file);
    const int extra=fgetc(file);
    if (ferror(file)) return HENKA_ERROR_PLATFORM;
    if (extra!=EOF) return HENKA_ERROR_LIMIT;
    henka_script_state_store* store=NULL;
    henka_result result=henka_script_state_store_create(&store);
    if (result==HENKA_SUCCESS) result=henka_checkpoint_decode(store,bytes,size,project,p,legacy,n);
    if (result==HENKA_SUCCESS)
    {
        result=henka_progress_insert_owned(candidate,legacy,store,false);
        if (result==HENKA_SUCCESS) { candidate->active=0U; store=NULL; }
    }
    henka_script_state_store_destroy(store);
    return result;
}

static henka_result henka_progress_read_path(const char* path,const char* project,size_t p,
    const char* legacy,size_t n,size_t limit,bool allow_project,henka_script_progress** out)
{
    *out=NULL;
    FILE* file=NULL;
    henka_result result=henka_checkpoint_open_read(path,&file);
    if (result!=HENKA_SUCCESS || !file) return result;
    unsigned char first[4];
    if (fread(first,1U,sizeof(first),file)!=sizeof(first))
        result=ferror(file) ? HENKA_ERROR_PLATFORM : HENKA_ERROR_INVALID_ARGUMENT;
    henka_script_progress* candidate=NULL;
    if (result==HENKA_SUCCESS) result=henka_script_progress_create(limit,&candidate);
    if (result==HENKA_SUCCESS)
    {
        candidate->project_scope_allowed=allow_project;
        const uint32_t magic=henka_script_state_read_u32(first);
        if (magic==HENKA_PROGRESS_MAGIC || magic==HENKA_PROGRESS_PROJECT_MAGIC)
            result=henka_progress_decode_envelope(file,first,project,p,candidate,magic==HENKA_PROGRESS_PROJECT_MAGIC);
        else if (magic==HENKA_CHECKPOINT_MAGIC) result=henka_progress_decode_v1(file,first,project,p,legacy,n,candidate);
        else result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (fclose(file)!=0 && result==HENKA_SUCCESS) result=HENKA_ERROR_PLATFORM;
    if (result==HENKA_SUCCESS) *out=candidate;
    else henka_script_progress_destroy(candidate);
    return result;
}

typedef struct henka_progress_write_context
{
    const henka_script_progress* progress;
    const char* project;
    size_t project_length;
} henka_progress_write_context;

static henka_result henka_progress_encode_store(const henka_script_state_store* store,
    unsigned char* payload,size_t capacity,size_t* length,bool allow_host_values)
{
    henka_script_state_store ordered=*store;
    qsort(ordered.entries,ordered.count,sizeof(ordered.entries[0]),henka_progress_state_entry_compare);
    return henka_script_state_encode(&ordered,payload,capacity,length,allow_host_values,!allow_host_values);
}

static henka_result henka_progress_write(FILE* file,const void* raw)
{
    const henka_progress_write_context* data=raw;
    const henka_script_progress* progress=data->progress;
    const char* active=henka_script_progress_get_active_scene(progress);
    if (!active) return HENKA_ERROR_INVALID_STATE;
    const size_t active_length=strlen(active);
    unsigned char header[HENKA_PROGRESS_HEADER_BYTES]={0};
    if (fwrite(header,1U,sizeof(header),file)!=sizeof(header)) return HENKA_ERROR_ASSET_SOURCE;
    henka_progress_stream stream={file,0U,UINT32_MAX};
    henka_result result=henka_progress_write_body(&stream,(const unsigned char*)data->project,data->project_length);
    if (result==HENKA_SUCCESS) result=henka_progress_write_body(&stream,(const unsigned char*)active,active_length);
    unsigned char payload[HENKA_SCRIPT_STATE_MAX_FILE_BYTES];
    if (progress->project_store && result==HENKA_SUCCESS)
    {
        size_t size=0U;
        result=henka_progress_encode_store(progress->project_store,payload,sizeof(payload),&size,true);
        unsigned char length[4];
        henka_script_state_write_u32(length,(uint32_t)size);
        if (result==HENKA_SUCCESS) result=henka_progress_write_body(&stream,length,sizeof(length));
        if (result==HENKA_SUCCESS) result=henka_progress_write_body(&stream,payload,size);
    }
    for (size_t i=0U;i<progress->count && result==HENKA_SUCCESS;++i)
    {
        const size_t path_length=strlen(progress->scenes[i].path);
        size_t payload_length=0U;
        /* Canonical record order for HCP2, without changing the HKS1 editor
         * serializer or the authoritative caller-owned State store. */
        result=henka_progress_encode_store(progress->scenes[i].store,payload,sizeof(payload),&payload_length,false);
        unsigned char entry[HENKA_PROGRESS_ENTRY_HEADER_BYTES];
        henka_script_state_write_u32(entry,(uint32_t)path_length);
        henka_script_state_write_u32(entry+4U,(uint32_t)payload_length);
        if (result==HENKA_SUCCESS) result=henka_progress_write_body(&stream,entry,sizeof(entry));
        if (result==HENKA_SUCCESS) result=henka_progress_write_body(&stream,
            (const unsigned char*)progress->scenes[i].path,path_length);
        if (result==HENKA_SUCCESS) result=henka_progress_write_body(&stream,payload,payload_length);
    }
    if (result==HENKA_SUCCESS)
    {
        henka_script_state_write_u32(header,progress->project_store?HENKA_PROGRESS_PROJECT_MAGIC:HENKA_PROGRESS_MAGIC);
        henka_script_state_write_u32(header+4U,progress->project_store?HENKA_PROGRESS_PROJECT_VERSION:HENKA_PROGRESS_VERSION);
        henka_script_state_write_u32(header+8U,(uint32_t)data->project_length);
        henka_script_state_write_u32(header+12U,(uint32_t)active_length);
        henka_script_state_write_u32(header+16U,(uint32_t)progress->count);
        henka_script_state_write_u64(header+20U,stream.remaining_or_written);
        henka_script_state_write_u32(header+28U,~stream.crc);
        if (fseek(file,0L,SEEK_SET)!=0 || fwrite(header,1U,sizeof(header),file)!=sizeof(header))
            result=HENKA_ERROR_ASSET_SOURCE;
    }
    return result;
}

henka_result henka_script_progress_load(henka_script_progress* progress,const char* root,const char* slot,
    const char* project,const char* legacy,bool* present)
{
    if (!present) return HENKA_ERROR_INVALID_ARGUMENT;
    *present=false;
    if (!progress) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t p=0U,n=0U;
    henka_result result=henka_checkpoint_project_identity(project,&p);
    if (result==HENKA_SUCCESS && legacy) result=henka_progress_validate_scene(legacy,&n);
    char* path=NULL;
    if (result==HENKA_SUCCESS) result=henka_checkpoint_path(root,slot,&path);
    henka_script_progress* candidate=NULL;
    if (result==HENKA_SUCCESS) result=henka_progress_read_path(path,project,p,legacy,n,progress->limit,progress->project_scope_allowed,&candidate);
    henka_free(path);
    if (result==HENKA_SUCCESS && candidate)
    {
        henka_progress_clear(progress); *progress=*candidate;
        henka_free(candidate); *present=true;
    }
    return result;
}

henka_result henka_script_progress_save(const henka_script_progress* progress,const char* root,const char* slot,
    const char* project,const char* legacy)
{
    if (!progress || !henka_script_progress_get_active_scene(progress)) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t p=0U,n=0U;
    henka_result result=henka_checkpoint_project_identity(project,&p);
    if (result==HENKA_SUCCESS && legacy) result=henka_progress_validate_scene(legacy,&n);
    char* path=NULL;
    if (result==HENKA_SUCCESS) result=henka_checkpoint_path(root,slot,&path);
    henka_script_progress* existing=NULL;
    if (result==HENKA_SUCCESS) result=henka_progress_read_path(path,project,p,legacy,n,progress->limit,progress->project_scope_allowed,&existing);
    /* Existing scene snapshots must not be silently discarded, including
     * the original HCP1 scene when an explicit migration is requested. */
    if (result==HENKA_SUCCESS && existing && existing->project_store && !progress->project_store)
        result=HENKA_ERROR_INVALID_STATE;
    size_t retained=0U;
    for (size_t i=0U;result==HENKA_SUCCESS && existing && i<existing->count;++i)
    {
        while (retained<progress->count &&
            strcmp(progress->scenes[retained].path,existing->scenes[i].path)<0) ++retained;
        if (retained==progress->count ||
            strcmp(progress->scenes[retained].path,existing->scenes[i].path)!=0||
            !henka_weather_checkpoint_retained(existing->scenes[i].store,progress->scenes[retained].store))
            result=HENKA_ERROR_INVALID_STATE;
    }
    if (result==HENKA_SUCCESS)
    {
        const henka_progress_write_context data={progress,project,p};
        result=existing ? henka_persistence_write_atomic_stream(path,henka_progress_write,&data) :
            henka_persistence_write_atomic_stream_new(path,henka_progress_write,&data);
    }
    henka_script_progress_destroy(existing);
    henka_free(path);
    return result;
}

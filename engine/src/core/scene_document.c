#include <henka/scene_document.h>
#include <henka/weather_track.h>
#include <henka/scene2d_runtime.h>

#include "../scene/scene_internal.h"
#include "checked.h"
#include "persistence_stream.h"

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#endif

#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/tilemap2d_atlas.h>

#define HENKA_SCENE_DOCUMENT_MAGIC_0 ((uint8_t)'H')
#define HENKA_SCENE_DOCUMENT_MAGIC_1 ((uint8_t)'S')
#define HENKA_SCENE_DOCUMENT_MAGIC_2 ((uint8_t)'C')
#define HENKA_SCENE_DOCUMENT_MAGIC_3 ((uint8_t)'N')
#define HENKA_SCENE_DOCUMENT_HEADER_BYTES 40U
#define HENKA_SCENE_DOCUMENT_FLAG_VISIBLE UINT32_C(1)
#define HENKA_SCENE_DOCUMENT_FLAG_RENDERER_ENABLED UINT32_C(2)
#define HENKA_SCENE_DOCUMENT_FLAG_MATERIAL_OVERRIDE UINT32_C(4)
#define HENKA_SCENE_DOCUMENT_FLAG_INTERACTION_ENABLED UINT32_C(8)
#define HENKA_SCENE_DOCUMENT_FLAG_PHYSICS_ENABLED UINT32_C(16)
#define HENKA_SCENE_DOCUMENT_FLAG_TRIGGER UINT32_C(32)
#define HENKA_SCENE_DOCUMENT_FLAG_AUDIO_ENABLED UINT32_C(64)
#define HENKA_SCENE_DOCUMENT_FLAG_AUDIO_LOOPING UINT32_C(128)
#define HENKA_SCENE_DOCUMENT_FLAG_AUDIO_SPATIAL UINT32_C(256)
#define HENKA_SCENE_DOCUMENT_FLAG_AUDIO_STREAMING UINT32_C(512)
#define HENKA_SCENE_DOCUMENT_FLAG_CHARACTER_CONTROLLER_ENABLED UINT32_C(1024)
#define HENKA_SCENE_DOCUMENT_FLAG_SPRITE2D UINT32_C(2048)
#define HENKA_SCENE_DOCUMENT_FLAG_TILEMAP2D UINT32_C(4096)
#define HENKA_SCENE_DOCUMENT_FLAG_TILESET2D UINT32_C(8192)
#define HENKA_SCENE_DOCUMENT_FLAG_PLAYER2D UINT32_C(16384)
#define HENKA_SCENE_DOCUMENT_FLAG_CAMERA_PROFILE2D UINT32_C(32768)
#define HENKA_SCENE_DOCUMENT_FLAG_PARALLAX2D UINT32_C(65536)
#define HENKA_SCENE_DOCUMENT_FLAG_REPEAT2D UINT32_C(131072)
#define HENKA_SCENE_DOCUMENT_FLAG_LIGHT2D UINT32_C(262144)
#define HENKA_SCENE_DOCUMENT_FLAG_PARTICLE2D UINT32_C(524288)
#define HENKA_SCENE_DOCUMENT_FLAG_PASSIVE_ANIMATION2D UINT32_C(1048576)
#define HENKA_SCENE_DOCUMENT_FLAG_PHYSICS2D_WORLD UINT32_C(2097152)
#define HENKA_SCENE_DOCUMENT_FLAG_CONTROLLER2D UINT32_C(4194304)
#define HENKA_SCENE_DOCUMENT_FLAG_NATIVE_METADATA UINT32_C(8388608)
#define HENKA_SCENE_DOCUMENT_FLAG_INTERACTION_PROXY UINT32_C(16777216)
#define HENKA_SCENE_DOCUMENT_FLAG_DESCRIPTORS UINT32_C(67108864)
#define HENKA_SCENE_DOCUMENT_FLAG_HINGED_DOOR UINT32_C(33554432)
#define HENKA_SCENE_DOCUMENT_PARTICLE2D_BYTES 88U
#define HENKA_SCENE_DOCUMENT_CAMERA_PROFILE2D_BYTES 44U
#define HENKA_SCENE_DOCUMENT_PLAYER2D_FIXED_BYTES 56U
#define HENKA_SCENE_DOCUMENT_TILEMAP2D_VALUE_COUNT 6U
#define HENKA_SCENE_DOCUMENT_SPRITE2D_VALUE_COUNT 23U
#define HENKA_SCENE_DOCUMENT_CAMERA_VALUE_COUNT 14U
#define HENKA_SCENE_DOCUMENT_ENVIRONMENT_VALUE_COUNT 49U
#define HENKA_SCENE_DOCUMENT_WEATHER_VALUE_COUNT 12U
#define HENKA_SCENE_DOCUMENT_RENDER_SETTINGS_VALUE_COUNT 18U
#define HENKA_SCENE_DOCUMENT_LIGHT_VALUE_COUNT 16U
#define HENKA_SCENE_DOCUMENT_PROBE_VALUE_COUNT 10U
#define HENKA_SCENE_DOCUMENT_RENDER_RESOURCES_VALUE_COUNT \
    (HENKA_SCENE_MAX_LOCAL_LIGHTS * HENKA_SCENE_DOCUMENT_LIGHT_VALUE_COUNT + \
        HENKA_SCENE_MAX_REFLECTION_PROBES * HENKA_SCENE_DOCUMENT_PROBE_VALUE_COUNT)
#define HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED UINT32_C(1)
#define HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_MANUAL_DIRECTION UINT32_C(2)
#define HENKA_SCENE_DOCUMENT_KNOWN_FLAGS ( \
    HENKA_SCENE_DOCUMENT_FLAG_VISIBLE | \
    HENKA_SCENE_DOCUMENT_FLAG_RENDERER_ENABLED | \
    HENKA_SCENE_DOCUMENT_FLAG_MATERIAL_OVERRIDE | \
    HENKA_SCENE_DOCUMENT_FLAG_INTERACTION_ENABLED | \
    HENKA_SCENE_DOCUMENT_FLAG_PHYSICS_ENABLED | \
    HENKA_SCENE_DOCUMENT_FLAG_TRIGGER | \
    HENKA_SCENE_DOCUMENT_FLAG_AUDIO_ENABLED | \
    HENKA_SCENE_DOCUMENT_FLAG_AUDIO_LOOPING | \
    HENKA_SCENE_DOCUMENT_FLAG_AUDIO_SPATIAL | \
    HENKA_SCENE_DOCUMENT_FLAG_AUDIO_STREAMING | \
    HENKA_SCENE_DOCUMENT_FLAG_CHARACTER_CONTROLLER_ENABLED | \
    HENKA_SCENE_DOCUMENT_FLAG_SPRITE2D | \
    HENKA_SCENE_DOCUMENT_FLAG_TILEMAP2D | \
    HENKA_SCENE_DOCUMENT_FLAG_TILESET2D | \
    HENKA_SCENE_DOCUMENT_FLAG_PLAYER2D | \
    HENKA_SCENE_DOCUMENT_FLAG_CAMERA_PROFILE2D | HENKA_SCENE_DOCUMENT_FLAG_PARALLAX2D | HENKA_SCENE_DOCUMENT_FLAG_REPEAT2D | \
    HENKA_SCENE_DOCUMENT_FLAG_LIGHT2D | HENKA_SCENE_DOCUMENT_FLAG_PARTICLE2D | HENKA_SCENE_DOCUMENT_FLAG_PASSIVE_ANIMATION2D | \
    HENKA_SCENE_DOCUMENT_FLAG_PHYSICS2D_WORLD | HENKA_SCENE_DOCUMENT_FLAG_CONTROLLER2D | HENKA_SCENE_DOCUMENT_FLAG_NATIVE_METADATA | HENKA_SCENE_DOCUMENT_FLAG_INTERACTION_PROXY | HENKA_SCENE_DOCUMENT_FLAG_HINGED_DOOR | HENKA_SCENE_DOCUMENT_FLAG_DESCRIPTORS)
#define HENKA_SCENE_DOCUMENT_BEHAVIOR_FLAG_ENABLED UINT32_C(1)
#define HENKA_SCENE_DOCUMENT_BEHAVIOR_KNOWN_FLAGS \
    HENKA_SCENE_DOCUMENT_BEHAVIOR_FLAG_ENABLED

typedef struct henka_scene_document_environment_value
{
    henka_vec3 ground_color;
    henka_vec3 horizon_color;
    henka_vec3 zenith_color;
    float intensity;
    float hdr_rotation;
    henka_scene_environment_mode mode;
    henka_scene_atmosphere_desc atmosphere;
    henka_scene_sun_desc sun;
    henka_scene_moon_desc moon;
    henka_scene_stars_desc stars;
    float time_of_day_hours;
    float day_length_seconds;
    float time_scale;
    bool time_of_day_enabled;
    henka_scene_cloud_desc clouds;
    float aerial_perspective_density;
    float moon_dark_fraction;
} henka_scene_document_environment_value;

typedef struct henka_scene_document_storage
{
    char scene_name[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    size_t object_count;
    uint64_t next_id;
    henka_audio_listener audio_listener;
    henka_scene_document_environment_value environment;
    henka_scene_precipitation_desc precipitation;
    henka_scene_document_weather_binding weather_binding;
    henka_scene_render_settings render_settings;
    henka_scene_render_resources render_resources;
    henka_local_light_extension extended_lights;
    bool has_camera;
    henka_camera camera;
    size_t object_capacity;
    henka_scene_document_object* objects;
} henka_scene_document_storage;

struct henka_scene_document
{
    henka_scene_document_storage* storage;
};

/* Object count is limited by representable wire identities and checked
 * allocation, not the former fixed in-memory inventory. Do not allocate
 * from an untrusted file-header count before decoding its records. */
static henka_result henka_scene_document_reserve_objects(
    henka_scene_document_storage* storage,size_t needed)
{
    if(needed<=storage->object_capacity)return HENKA_SUCCESS;
    size_t capacity=0,bytes=0;
    if(!henka_checked_array_capacity(storage->object_capacity,needed,8U,
        sizeof(*storage->objects),UINT32_MAX,&capacity)||
        !henka_checked_size_multiply(capacity,sizeof(*storage->objects),&bytes))
        return HENKA_ERROR_LIMIT;
    henka_scene_document_object* objects=henka_realloc(storage->objects,bytes);
    if(!objects)return HENKA_ERROR_OUT_OF_MEMORY;
    storage->objects=objects;storage->object_capacity=capacity;
    return HENKA_SUCCESS;
}
static void henka_scene_document_retire_storage(henka_scene_document_storage* storage)
{
    if(!storage)return;
    henka_free(storage->objects);
    henka_free(storage->extended_lights.entries);
    henka_free(storage);
}

#define HENKA_SCENE_DOCUMENT_PRECIPITATION_WIRE_BYTES (12U*sizeof(uint32_t))

static bool henka_scene_document_has_precipitation(const henka_scene_document_storage* storage)
{
    const henka_scene_precipitation_desc* p=&storage->precipitation;
    return p->rain!=0.0f || p->snow!=0.0f || p->wind.x!=0.0f || p->wind.y!=0.0f ||
        p->rain_offset.x!=0.0f || p->rain_offset.y!=0.0f || p->rain_offset.z!=0.0f ||
        p->snow_offset.x!=0.0f || p->snow_offset.y!=0.0f || p->snow_offset.z!=0.0f ||
        p->storm_strength!=0.0f || p->storm_phase!=0.0f;
}

#define HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_RECORD_BYTES (6U*sizeof(uint32_t))
static size_t henka_scene_document_spot_cutoff_count(const henka_scene_document_storage* storage)
{
    size_t count=0;
    for(size_t i=0;i<HENKA_SCENE_MAX_LOCAL_LIGHTS;++i)
        if(storage->render_resources.local_light_active[i] &&
           storage->render_resources.local_lights[i].upper_cutoff.enabled)++count;
    for(size_t i=0;i<storage->extended_lights.count;++i)
        if(storage->extended_lights.entries[i].light.upper_cutoff.enabled)++count;
    return count;
}
static uint32_t henka_scene_document_writer_version(const henka_scene_document_storage* storage)
{
    if(storage->weather_binding.relative_path[0]) return HENKA_SCENE_DOCUMENT_WEATHER_BINDING_FORMAT_VERSION;
    for (size_t i=0U;i<storage->object_count;++i)
        if (storage->objects[i].physics.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH &&
            storage->objects[i].source.native_metadata_path[0])
            return HENKA_SCENE_DOCUMENT_MATERIAL_TRIANGLE_FORMAT_VERSION;
    if(henka_scene_document_spot_cutoff_count(storage))
        return HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_FORMAT_VERSION;
    for (size_t i = 0U; i < storage->object_count; ++i)
        if (storage->objects[i].physics.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
            return HENKA_SCENE_DOCUMENT_NATIVE_TRIANGLE_FORMAT_VERSION;
    for (size_t i = 0U; i < storage->object_count; ++i)
        if (storage->objects[i].renderer.texture_descriptor_mask)
            return HENKA_SCENE_DOCUMENT_DESCRIPTOR_FORMAT_VERSION;
    bool has_proxy=false,has_oriented=false;
    for(size_t i=0U;i<storage->object_count;++i)
    {
        if(storage->objects[i].hinged_door.enabled) return HENKA_SCENE_DOCUMENT_HINGED_DOOR_FORMAT_VERSION;
        if(storage->objects[i].physics.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX)
            has_oriented=true;
        if(storage->objects[i].interaction.proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
            has_proxy=true;
    }
    if(has_oriented) return HENKA_SCENE_DOCUMENT_ORIENTED_BOX_FORMAT_VERSION;
    if(has_proxy) return HENKA_SCENE_DOCUMENT_INTERACTION_PROXY_FORMAT_VERSION;
    if(henka_scene_document_has_precipitation(storage)) return HENKA_SCENE_DOCUMENT_PRECIPITATION_FORMAT_VERSION;
    return storage->extended_lights.count?HENKA_SCENE_DOCUMENT_EXTENDED_LIGHT_FORMAT_VERSION:
        HENKA_SCENE_DOCUMENT_INLINE_LIGHT_FORMAT_VERSION;
}

typedef struct henka_scene_document_writer
{
    uint8_t* data;
    size_t capacity;
    size_t position;
    bool failed;
} henka_scene_document_writer;

typedef struct henka_scene_document_reader
{
    const uint8_t* data;
    size_t size;
    size_t position;
    bool failed;
} henka_scene_document_reader;

static bool henka_scene_document_size_add(size_t* value, size_t addition)
{
    if (value == NULL || addition > SIZE_MAX - *value)
    {
        return false;
    }
    *value += addition;
    return true;
}

static henka_result henka_scene_document_validate_parent_links(
    const henka_scene_document_storage* storage,
    henka_scene_document_id replacement_id,
    henka_scene_document_id replacement_parent_id,
    bool has_replacement)
{
    for (size_t index = 0U; index < storage->object_count; ++index)
    {
        henka_scene_document_id current_id = storage->objects[index].id;
        for (size_t depth = 0U; depth <= storage->object_count; ++depth)
        {
            henka_scene_document_id parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
            size_t current_index = SIZE_MAX;
            if (current_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
            {
                break;
            }
            for (size_t candidate_index = 0U;
                 candidate_index < storage->object_count;
                 ++candidate_index)
            {
                if (storage->objects[candidate_index].id == current_id)
                {
                    current_index = candidate_index;
                    break;
                }
            }
            if (current_index == SIZE_MAX)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            parent_id = has_replacement && current_id == replacement_id
                ? replacement_parent_id
                : storage->objects[current_index].parent_id;
            if (parent_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
            {
                current_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
                break;
            }
            if (parent_id == current_id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            current_id = parent_id;
        }
        if (current_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return HENKA_SUCCESS;
}

static size_t henka_scene_document_bounded_length(const char* value, size_t capacity)
{
    size_t length = 0U;
    if (value == NULL)
    {
        return capacity;
    }
    while (length < capacity && value[length] != '\0')
    {
        ++length;
    }
    return length;
}

static bool henka_scene_document_string_is_valid(
    const char* value,
    size_t capacity,
    bool allow_empty)
{
    size_t index;
    size_t length;

    if (value == NULL)
    {
        return false;
    }
    length = henka_scene_document_bounded_length(value, capacity);
    if (length >= capacity || (!allow_empty && length == 0U))
    {
        return false;
    }
    for (index = 0U; index < length; ++index)
    {
        const unsigned char character = (unsigned char)value[index];
        if (character < 0x20U && character != '\t')
        {
            return false;
        }
    }
    return true;
}

static bool henka_scene_document_scene_name_is_valid(const char* name)
{
    size_t index;
    const size_t length = henka_scene_document_bounded_length(
        name,
        HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES);

    if (name == NULL || length == 0U ||
        length >= HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES)
    {
        return false;
    }
    for (index = 0U; index < length; ++index)
    {
        const unsigned char character = (unsigned char)name[index];
        if (character < 0x20U || character == 0x7FU)
        {
            return false;
        }
    }
    return true;
}

static henka_result henka_scene_document_validate_path(const char* path, bool allow_empty)
{
    char* resolved = NULL;
    henka_result result;

    if (!henka_scene_document_string_is_valid(
            path,
            HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES,
            allow_empty))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (allow_empty && path[0] == '\0')
    {
        return HENKA_SUCCESS;
    }
    result = henka_path_resolve_confined(".", path, &resolved);
    henka_free(resolved);
    return result;
}

static bool henka_scene_document_string_has_suffix(
    const char* value,
    const char* suffix)
{
    const size_t value_length = value == NULL ? 0U : strlen(value);
    const size_t suffix_length = suffix == NULL ? 0U : strlen(suffix);
    return suffix_length > 0U && value_length >= suffix_length &&
        strcmp(value + value_length - suffix_length, suffix) == 0;
}

static henka_result weather_binding_validate(const henka_scene_document_weather_binding* binding)
{
    if(!binding) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_scene_document_validate_path(binding->relative_path,true);
    if(r!=HENKA_SUCCESS) return r;
    if(!binding->relative_path[0])
        return binding->initial_tick==0U?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
    return henka_scene_document_string_has_suffix(binding->relative_path,".hwtk")?
        HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
}
static bool weather_binding_matches(const henka_scene_document_storage* storage,
    const henka_scene_weather_state* sampled)
{
    const henka_scene_cloud_desc* a=&storage->environment.clouds,*b=&sampled->clouds;
    const henka_scene_precipitation_desc* p=&storage->precipitation,*q=&sampled->precipitation;
    /* Compare semantic fields, not struct padding or unrelated environment values. */
    return a->enabled==b->enabled&&a->coverage==b->coverage&&a->density==b->density&&
        a->base_height==b->base_height&&a->thickness==b->thickness&&a->horizontal_scale==b->horizontal_scale&&
        a->wind.x==b->wind.x&&a->wind.y==b->wind.y&&a->offset.x==b->offset.x&&a->offset.y==b->offset.y&&
        a->shadow_strength==b->shadow_strength&&storage->environment.aerial_perspective_density==sampled->aerial_perspective_density&&
        p->rain==q->rain&&p->snow==q->snow&&p->wind.x==q->wind.x&&p->wind.y==q->wind.y&&
        p->rain_offset.x==q->rain_offset.x&&p->rain_offset.y==q->rain_offset.y&&p->rain_offset.z==q->rain_offset.z&&
        p->snow_offset.x==q->snow_offset.x&&p->snow_offset.y==q->snow_offset.y&&p->snow_offset.z==q->snow_offset.z&&
        p->storm_strength==q->storm_strength&&p->storm_phase==q->storm_phase;
}

static henka_result weather_binding_sample(const henka_scene_document_weather_binding* binding,
    const char* root,henka_scene_weather_state* out,
    const henka_scene_document_storage* expected,henka_weather_track* out_track)
{
    henka_result r=weather_binding_validate(binding);
    if(r!=HENKA_SUCCESS) return r;
    if(!root||!out||!binding->relative_path[0]) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_weather_track* tracks=henka_calloc(2U,sizeof(*tracks));
    unsigned char* bytes=henka_malloc(HENKA_WEATHER_TRACK_MAX_BYTES);
    if(!tracks||!bytes) r=HENKA_ERROR_OUT_OF_MEMORY;
    else
    {
        size_t size=0U;
        r=henka_persistence_read_confined_bytes(root,binding->relative_path,bytes,HENKA_WEATHER_TRACK_MAX_BYTES,&size);
        if(r==HENKA_SUCCESS) r=henka_weather_track_decode(bytes,size,&tracks[0],&tracks[1]);
        if(r==HENKA_SUCCESS)
        {
            const henka_weather_track* t=&tracks[0];
            /* Binding stores an exact cursor, not a silently clamped/wrapped request. */
            if(t->loop_period?binding->initial_tick>=t->loop_period:
                binding->initial_tick>t->keys[t->count-1U].tick)
                r=HENKA_ERROR_INVALID_ARGUMENT;
            else
            {
                henka_scene_weather_state sampled;
                r=henka_scene_weather_sample(t->keys,t->count,t->loop_period,binding->initial_tick,&sampled);
                if(r==HENKA_SUCCESS&&expected&&!weather_binding_matches(expected,&sampled))
                    r=HENKA_ERROR_INVALID_STATE;
                if(r==HENKA_SUCCESS)
                {
                    *out=sampled;
                    if(out_track) *out_track=*t;
                }
            }
        }
    }
    henka_free(bytes); henka_free(tracks);
    return r;
}
static henka_result weather_binding_verify(const henka_scene_document_storage* storage,const char* root,
    henka_weather_track* out_track)
{
    if(!storage->weather_binding.relative_path[0])
        return out_track?HENKA_ERROR_INVALID_STATE:HENKA_SUCCESS;
    if(storage->environment.mode!=HENKA_SCENE_ENVIRONMENT_PROCEDURAL||
        storage->environment.time_of_day_enabled) return HENKA_ERROR_INVALID_STATE;
    henka_scene_weather_state sampled;
    return weather_binding_sample(&storage->weather_binding,root,&sampled,storage,out_track);
}

static henka_result henka_scene_document_validate_behavior(
    const henka_scene_document_behavior* behavior)
{
    const char* expected_suffix;
    if (behavior == NULL ||
        behavior->id == HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID ||
        behavior->language < HENKA_SCRIPT_LANGUAGE_LUA ||
        behavior->language > HENKA_SCRIPT_LANGUAGE_HENKASCRIPT ||
        !henka_scene_document_string_is_valid(
            behavior->asset_path,
            HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES,
            false) ||
        henka_scene_document_validate_path(behavior->asset_path, false) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    expected_suffix = behavior->language == HENKA_SCRIPT_LANGUAGE_LUA
        ? ".lua"
        : ".hks";
    return henka_scene_document_string_has_suffix(behavior->asset_path, expected_suffix)
        ? HENKA_SUCCESS
        : HENKA_ERROR_INVALID_ARGUMENT;
}

static bool henka_scene_document_finite_vec3(henka_vec3 value)
{
    return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

static bool henka_scene_document_finite_vec4(henka_vec4 value)
{
    return isfinite(value.x) && isfinite(value.y) &&
        isfinite(value.z) && isfinite(value.w);
}

static bool henka_scene_document_validate_environment_value(
    const henka_scene_document_environment_value* environment)
{
    float direction_length;

    if (environment == NULL ||
        !henka_scene_document_finite_vec3(environment->ground_color) ||
        !henka_scene_document_finite_vec3(environment->horizon_color) ||
        !henka_scene_document_finite_vec3(environment->zenith_color) ||
        !isfinite(environment->intensity) ||
        !isfinite(environment->hdr_rotation) ||
        environment->ground_color.x < 0.0f || environment->ground_color.x > 16.0f ||
        environment->ground_color.y < 0.0f || environment->ground_color.y > 16.0f ||
        environment->ground_color.z < 0.0f || environment->ground_color.z > 16.0f ||
        environment->horizon_color.x < 0.0f || environment->horizon_color.x > 16.0f ||
        environment->horizon_color.y < 0.0f || environment->horizon_color.y > 16.0f ||
        environment->horizon_color.z < 0.0f || environment->horizon_color.z > 16.0f ||
        environment->zenith_color.x < 0.0f || environment->zenith_color.x > 16.0f ||
        environment->zenith_color.y < 0.0f || environment->zenith_color.y > 16.0f ||
        environment->zenith_color.z < 0.0f || environment->zenith_color.z > 16.0f ||
        environment->intensity < 0.0f || environment->intensity > 16.0f ||
        environment->hdr_rotation < -1000000.0f || environment->hdr_rotation > 1000000.0f ||
        environment->mode < HENKA_SCENE_ENVIRONMENT_GRADIENT ||
        environment->mode > HENKA_SCENE_ENVIRONMENT_PROCEDURAL ||
        !isfinite(environment->atmosphere.rayleigh_scattering) ||
        !isfinite(environment->atmosphere.mie_scattering) ||
        !isfinite(environment->atmosphere.mie_anisotropy) ||
        !isfinite(environment->atmosphere.density) ||
        !isfinite(environment->atmosphere.turbidity) ||
        !isfinite(environment->atmosphere.ozone_absorption) ||
        !isfinite(environment->atmosphere.atmosphere_height) ||
        !isfinite(environment->atmosphere.planet_radius) ||
        !henka_scene_document_finite_vec3(environment->atmosphere.ground_albedo) ||
        !isfinite(environment->atmosphere.horizon_intensity) ||
        environment->atmosphere.rayleigh_scattering < 0.0f ||
            environment->atmosphere.rayleigh_scattering > 8.0f ||
        environment->atmosphere.mie_scattering < 0.0f ||
            environment->atmosphere.mie_scattering > 8.0f ||
        environment->atmosphere.mie_anisotropy < -0.99f ||
            environment->atmosphere.mie_anisotropy > 0.99f ||
        environment->atmosphere.density < 0.0f || environment->atmosphere.density > 8.0f ||
        environment->atmosphere.turbidity < 0.0f || environment->atmosphere.turbidity > 32.0f ||
        environment->atmosphere.ozone_absorption < 0.0f ||
            environment->atmosphere.ozone_absorption > 8.0f ||
        environment->atmosphere.atmosphere_height <= 0.0f ||
            environment->atmosphere.atmosphere_height > 100000.0f ||
        environment->atmosphere.planet_radius <= 0.0f ||
            environment->atmosphere.planet_radius > 1000000000.0f ||
        environment->atmosphere.ground_albedo.x < 0.0f ||
            environment->atmosphere.ground_albedo.x > 16.0f ||
        environment->atmosphere.ground_albedo.y < 0.0f ||
            environment->atmosphere.ground_albedo.y > 16.0f ||
        environment->atmosphere.ground_albedo.z < 0.0f ||
            environment->atmosphere.ground_albedo.z > 16.0f ||
        environment->atmosphere.horizon_intensity < 0.0f ||
            environment->atmosphere.horizon_intensity > 16.0f ||
        !henka_scene_cloud_validate(&environment->clouds) ||
        !isfinite(environment->moon_dark_fraction) ||
        environment->moon_dark_fraction < 0.0f || environment->moon_dark_fraction > 1.0f ||
        !isfinite(environment->aerial_perspective_density) ||
        environment->aerial_perspective_density < 0.0f ||
        environment->aerial_perspective_density > 0.1f ||
        !isfinite(environment->time_of_day_hours) ||
        !isfinite(environment->day_length_seconds) ||
        !isfinite(environment->time_scale) ||
        environment->time_of_day_hours < 0.0f ||
        environment->time_of_day_hours >= 24.0f ||
        environment->day_length_seconds <= 0.0f ||
        environment->day_length_seconds > 604800.0f ||
        environment->time_scale < -64.0f || environment->time_scale > 64.0f ||
        !isfinite(environment->stars.intensity) ||
        !isfinite(environment->stars.rotation) ||
        environment->stars.intensity < 0.0f || environment->stars.intensity > 16.0f ||
        environment->stars.rotation < -1000000.0f || environment->stars.rotation > 1000000.0f)
    {
        return false;
    }

    if (environment->sun.enabled)
    {
        direction_length = henka_vec3_length(environment->sun.direction);
        if (!henka_scene_document_finite_vec3(environment->sun.direction) ||
            !henka_scene_document_finite_vec3(environment->sun.color) ||
            !isfinite(environment->sun.intensity) ||
            !isfinite(environment->sun.angular_radius) ||
            direction_length <= 0.000001f ||
            environment->sun.color.x < 0.0f || environment->sun.color.x > 16.0f ||
            environment->sun.color.y < 0.0f || environment->sun.color.y > 16.0f ||
            environment->sun.color.z < 0.0f || environment->sun.color.z > 16.0f ||
            environment->sun.intensity < 0.0f || environment->sun.intensity > 64.0f ||
            environment->sun.angular_radius < 0.0001f || environment->sun.angular_radius > 0.5f)
        {
            return false;
        }
    }
    if (environment->moon.enabled)
    {
        direction_length = henka_vec3_length(environment->moon.direction);
        if (!henka_scene_document_finite_vec3(environment->moon.direction) ||
            !henka_scene_document_finite_vec3(environment->moon.color) ||
            !isfinite(environment->moon.intensity) ||
            !isfinite(environment->moon.angular_radius) ||
            direction_length <= 0.000001f ||
            environment->moon.color.x < 0.0f || environment->moon.color.x > 16.0f ||
            environment->moon.color.y < 0.0f || environment->moon.color.y > 16.0f ||
            environment->moon.color.z < 0.0f || environment->moon.color.z > 16.0f ||
            environment->moon.intensity < 0.0f || environment->moon.intensity > 16.0f ||
            environment->moon.angular_radius < 0.0001f || environment->moon.angular_radius > 0.5f)
        {
            return false;
        }
    }
    return true;
}

static henka_scene_document_environment_value
henka_scene_document_environment_from_runtime(
    henka_scene_environment_desc environment)
{
    return (henka_scene_document_environment_value){
        environment.ground_color,
        environment.horizon_color,
        environment.zenith_color,
        environment.intensity,
        environment.hdr_rotation,
        environment.mode,
        environment.atmosphere,
        environment.sun,
        environment.moon,
        environment.stars,
        environment.time_of_day_hours,
        environment.day_length_seconds,
        environment.time_scale,
        environment.time_of_day_enabled,
        environment.clouds,
        environment.aerial_perspective_density,
        environment.moon_dark_fraction};
}

static henka_scene_environment_desc
henka_scene_document_environment_to_runtime(
    const henka_scene_document_environment_value* environment)
{
    henka_scene_environment_desc runtime = henka_scene_environment_default();
    runtime.ground_color = environment->ground_color;
    runtime.horizon_color = environment->horizon_color;
    runtime.zenith_color = environment->zenith_color;
    runtime.intensity = environment->intensity;
    runtime.hdr_texture = NULL;
    runtime.hdr_rotation = environment->hdr_rotation;
    runtime.mode = environment->mode;
    runtime.atmosphere = environment->atmosphere;
    runtime.sun = environment->sun;
    runtime.moon = environment->moon;
    runtime.stars = environment->stars;
    runtime.time_of_day_hours = environment->time_of_day_hours;
    runtime.day_length_seconds = environment->day_length_seconds;
    runtime.time_scale = environment->time_scale;
    runtime.time_of_day_enabled = environment->time_of_day_enabled;
    runtime.clouds = environment->clouds;
    runtime.aerial_perspective_density = environment->aerial_perspective_density;
    runtime.moon_dark_fraction = environment->moon_dark_fraction;
    return runtime;
}

static henka_scene_document_environment_value
henka_scene_document_environment_default(void)
{
    return henka_scene_document_environment_from_runtime(
        henka_scene_environment_default());
}

static bool henka_scene_document_finite_quat(henka_quat value)
{
    const float length_squared = value.x * value.x + value.y * value.y +
        value.z * value.z + value.w * value.w;
    return isfinite(length_squared) && length_squared > FLT_EPSILON;
}

static bool henka_scene_document_valid_transform(const henka_transform* transform)
{
    return transform != NULL &&
        henka_scene_document_finite_vec3(transform->position) &&
        henka_scene_document_finite_quat(transform->rotation) &&
        henka_scene_document_finite_vec3(transform->scale) &&
        transform->scale.x != 0.0f &&
        transform->scale.y != 0.0f &&
        transform->scale.z != 0.0f;
}

static bool henka_scene_document_valid_audio_listener(henka_audio_listener listener)
{
    const float forward_length = henka_vec3_length(listener.forward);
    const float up_length = henka_vec3_length(listener.up);
    const float right_length = henka_vec3_length(henka_vec3_cross(
        listener.forward,
        listener.up));
    return henka_scene_document_finite_vec3(listener.position) &&
        henka_scene_document_finite_vec3(listener.forward) &&
        henka_scene_document_finite_vec3(listener.up) &&
        isfinite(forward_length) != 0 && forward_length > 0.0f &&
        isfinite(up_length) != 0 && up_length > 0.0f &&
        isfinite(right_length) != 0 && right_length > 0.0001f;
}

static henka_result henka_scene_document_validate_sprite2d(const henka_scene_document_object* object)
{
    const henka_scene_document_sprite2d* s = &object->sprite2d;
    if (!s->enabled) return HENKA_SUCCESS;
    if (object->source.kind != HENKA_SCENE_DOCUMENT_SOURCE_NONE ||
        object->renderer.material_override || object->renderer.material_path[0] != '\0' ||
        object->renderer.texture_override_mask != 0U || object->physics.enabled ||
        object->character_controller.enabled ||
        henka_scene_document_validate_path(s->atlas_path, false) != HENKA_SUCCESS ||
        henka_texture_descriptor_validate(&s->descriptor) != HENKA_SUCCESS ||
        s->descriptor.vertical_flip != s->region.texture_vertically_flipped)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_sprite2d_item item = {object->transform, s->region, s->tint,
        object->id, 1U, 0U, s->layer, s->order, object->visible && object->renderer.enabled};
    return henka_sprite2d_validate_item(&item);
}

static henka_result henka_scene_document_validate_tilemap2d(const henka_scene_document_object* object)
{
    const henka_scene_document_tilemap2d* t=&object->tilemap2d;
    if (!t->enabled) return HENKA_SUCCESS;
    henka_scene2d_transform planar;
    if (object->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID || object->sprite2d.enabled ||
        object->source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_NONE || object->renderer.material_override ||
        object->renderer.material_path[0]!='\0' || object->renderer.texture_override_mask!=0U ||
        object->physics.enabled || object->character_controller.enabled || object->audio.enabled ||
        (object->interaction.enabled || object->interaction.proxy_parent_id!=0U) || object->behavior_count!=0U ||
        henka_scene2d_transform_decode(&object->transform,&planar)!=HENKA_SUCCESS ||
        planar.rotation_radians!=0.0f ||
        henka_scene_document_validate_path(t->layer_path,false)!=HENKA_SUCCESS ||
        !henka_scene_document_string_has_suffix(t->layer_path,".h2tm") ||
        henka_scene_document_validate_path(t->atlas_path,false)!=HENKA_SUCCESS ||
        henka_scene_document_validate_path(t->tileset_path,true)!=HENKA_SUCCESS ||
        (t->tileset_path[0] && !henka_scene_document_string_has_suffix(t->tileset_path,".h2ts")) ||
        !t->tile_width || !t->tile_height || !t->texture_width || !t->texture_height ||
        t->texture_width%t->tile_width || t->texture_height%t->tile_height)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_tilemap2d_atlas_grid grid={t->texture_width,t->texture_height,0,0,
        t->tile_width,t->tile_height,t->texture_width/t->tile_width,
        t->texture_height/t->tile_height,0,0,16.0f,false};
    size_t count;
    return henka_tilemap2d_grid_definitions(&grid,1U,NULL,0U,&count);
}

static bool henka_scene_document_animation_binding_valid(const henka_scene_document_sprite2d* sprite,
    const char* path,uint64_t initial)
{
    const henka_sprite2d_region* r=&sprite->region;
    return initial && henka_scene_document_validate_path(path,false)==HENKA_SUCCESS &&
        henka_scene_document_string_has_suffix(path,".hag2") &&
        r->width && r->height && !(r->texture_width%r->width) && !(r->texture_height%r->height) &&
        !(r->x%r->width) && !(r->y%r->height) &&
        (uint64_t)(r->texture_width/r->width)*(r->texture_height/r->height)<=HENKA_ANIMATION2D_MAX_REGIONS;
}

static henka_result henka_scene_document_validate_passive_animation2d(const henka_scene_document_object* o)
{
    if (!o->animation2d_enabled) return HENKA_SUCCESS;
    if (!o->sprite2d.enabled || o->player2d.enabled || o->particle2d_enabled ||
        !henka_scene_document_animation_binding_valid(&o->sprite2d,o->animation2d_path,o->animation2d_initial_state))
        return HENKA_ERROR_INVALID_ARGUMENT;
    return HENKA_SUCCESS;
}

static henka_result henka_scene_document_validate_player2d(const henka_scene_document_object* o)
{
    const henka_scene_document_player2d* p=&o->player2d;
    if (!p->enabled) return HENKA_SUCCESS;
    if (!o->sprite2d.enabled || o->tilemap2d.enabled ||
        o->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID || o->audio.enabled ||
        (o->interaction.enabled || o->interaction.proxy_parent_id!=0U) || o->behavior_count ||
        henka_controller2d_validate_config(&p->controller)!=HENKA_SUCCESS ||
        henka_scene_document_validate_path(p->animation_path,true)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->camera_profile_enabled && henka_camera2d_validate_profile(&p->camera_profile)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->animation_path[0])
    {
        if (!henka_scene_document_animation_binding_valid(&o->sprite2d,p->animation_path,p->initial_state))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    else if (p->initial_state) return HENKA_ERROR_INVALID_ARGUMENT;
    if (henka_scene_document_validate_path(p->physics_world_path,true)!=HENKA_SUCCESS ||
        (p->physics_world_path[0] && !henka_scene_document_string_has_suffix(p->physics_world_path,".h2pw")) ||
        (p->collision_layer && !p->physics_world_path[0]) ||
        !isfinite(p->collision_friction) || p->collision_friction<0 || p->collision_friction>1 ||
        (!p->collision_layer && p->collision_friction!=0)) return HENKA_ERROR_INVALID_ARGUMENT;
    return HENKA_SUCCESS;
}

static henka_result henka_scene_document_validate_controller2d(const henka_scene_document_object* o)
{
    const henka_scene_document_controller2d* c=&o->controller2d;
    if (!c->enabled) return HENKA_SUCCESS;
    if (!o->sprite2d.enabled || o->player2d.enabled || o->tilemap2d.enabled ||
        o->particle2d_enabled || o->parallax2d_enabled || o->physics.enabled ||
        o->character_controller.enabled || o->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID ||
        o->light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE ||
        !isfinite(c->collision_friction) || c->collision_friction<0 || c->collision_friction>1 ||
        (!c->collision_layer && c->collision_friction!=0)) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_controller2d_validate_config(&c->config);
}

static henka_result henka_scene_document_validate_light2d(const henka_scene_document_object* o)
{
    const henka_scene_document_light2d* l=&o->light2d;
    if (l->kind==HENKA_DOCUMENT_LIGHT2D_NONE) return HENKA_SUCCESS;
    henka_scene2d_transform planar;
    if (o->source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_NONE || o->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID ||
        o->sprite2d.enabled || o->tilemap2d.enabled || o->player2d.enabled || o->parallax2d_enabled ||
        o->physics.enabled || o->character_controller.enabled || o->audio.enabled || (o->interaction.enabled || o->interaction.proxy_parent_id!=0U) ||
        o->behavior_count || o->renderer.material_override || o->renderer.material_path[0] ||
        o->renderer.texture_override_mask ||
        henka_scene2d_transform_decode(&o->transform,&planar)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_light2d_frame f={0};
    if (l->kind==HENKA_DOCUMENT_LIGHT2D_AMBIENT)
    {
        f.ambient=l->color;f.minimum_layer=l->minimum_layer;f.maximum_layer=l->maximum_layer;
    }
    else if (l->kind==HENKA_DOCUMENT_LIGHT2D_POINT)
    {
        f.point_count=1;
        f.points[0]=(henka_light2d_point){planar.position,l->radius,l->intensity,l->color,l->minimum_layer,l->maximum_layer,l->mask};
    }
    else if (l->kind==HENKA_DOCUMENT_LIGHT2D_OCCLUDER)
    {
        if (planar.rotation_radians!=0 || !(l->half.x>0) || !(l->half.y>0)) return HENKA_ERROR_INVALID_ARGUMENT;
        f.occluder_count=1;
        f.occluders[0]=(henka_light2d_occluder){{planar.position.x-l->half.x,planar.position.y-l->half.y},
            {planar.position.x+l->half.x,planar.position.y+l->half.y},l->mask};
    }
    else return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_light2d_validate(&f);
}

static void henka_scene_document_normalize_light2d(henka_scene_document_light2d* l)
{
    if (l->kind==HENKA_DOCUMENT_LIGHT2D_NONE) *l=(henka_scene_document_light2d){0};
    else if (l->kind==HENKA_DOCUMENT_LIGHT2D_AMBIENT)
    { l->radius=0;l->intensity=0;l->mask=0;l->half=(henka_vec2){0}; }
    else if (l->kind==HENKA_DOCUMENT_LIGHT2D_POINT) l->half=(henka_vec2){0};
    else if (l->kind==HENKA_DOCUMENT_LIGHT2D_OCCLUDER)
    { l->color=(henka_vec3){0};l->radius=0;l->intensity=0;l->minimum_layer=0;l->maximum_layer=0; }
}

static henka_result henka_scene_document_validate_particle2d(const henka_scene_document_object* o)
{
    if (!o->particle2d_enabled) return HENKA_SUCCESS;
    if (!o->sprite2d.enabled || o->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID || o->player2d.enabled ||
        o->tilemap2d.enabled || o->parallax2d_enabled || o->light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE ||
        o->physics.enabled || o->character_controller.enabled || o->audio.enabled ||
        (o->interaction.enabled || o->interaction.proxy_parent_id!=0U) || o->behavior_count) return HENKA_ERROR_INVALID_ARGUMENT;
    if (o->particle2d_activation==HENKA_PARTICLE2D_AUTOSTART)
    {
        if (o->particle2d_event_id) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    else if ((o->particle2d_activation!=HENKA_PARTICLE2D_TRIGGER_BEGIN &&
        o->particle2d_activation!=HENKA_PARTICLE2D_GRAPH_ENTRY) || !o->particle2d.duration_ticks)
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t maximum;
    const henka_scene_document_sprite2d* s=&o->sprite2d;
    const henka_sprite2d_item source={o->transform,s->region,s->tint,o->id,1U,0U,s->layer,s->order,
        o->visible && o->renderer.enabled};
    return henka_particle2d_validate_source(&o->particle2d,&source,&maximum);
}

henka_result henka_scene_document_overlay_material_values(
    const henka_scene_document_renderer* renderer,
    henka_material* in_out_material)
{
    if (renderer == NULL || in_out_material == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    in_out_material->type = renderer->material_type;
    in_out_material->base_color_uv_set = renderer->base_color_uv_set;
    in_out_material->normal_uv_set = renderer->normal_uv_set;
    in_out_material->metallic_roughness_uv_set = renderer->metallic_roughness_uv_set;
    in_out_material->occlusion_uv_set = renderer->occlusion_uv_set;
    in_out_material->emissive_uv_set = renderer->emissive_uv_set;
    in_out_material->transmission_uv_set = renderer->transmission_uv_set;
    in_out_material->thickness_uv_set = renderer->thickness_uv_set;
    in_out_material->base_color = renderer->base_color;
    in_out_material->metallic = renderer->metallic;
    in_out_material->roughness = renderer->roughness;
    in_out_material->emissive_color = renderer->emissive;
    in_out_material->emissive_strength = renderer->emissive_strength;
    in_out_material->specular_factor = renderer->specular_factor;
    in_out_material->specular_color = renderer->specular_color;
    in_out_material->ior = renderer->ior;
    in_out_material->transmission = renderer->transmission;
    in_out_material->thickness = renderer->thickness;
    in_out_material->attenuation_distance = renderer->attenuation_distance;
    in_out_material->attenuation_color = renderer->attenuation_color;
    in_out_material->subsurface = renderer->subsurface;
    in_out_material->subsurface_color = renderer->subsurface_color;
    in_out_material->normal_scale = renderer->normal_scale;
    in_out_material->occlusion_strength = renderer->occlusion_strength;
    in_out_material->clearcoat = renderer->clearcoat;
    in_out_material->clearcoat_roughness = renderer->clearcoat_roughness;
    in_out_material->alpha_cutoff = renderer->alpha_cutoff;
    in_out_material->alpha_mode = renderer->alpha_mode;
    in_out_material->use_texture = renderer->use_texture;
    in_out_material->use_lighting = renderer->use_lighting;
    in_out_material->depth_test = renderer->depth_test;
    in_out_material->double_sided = renderer->double_sided;
    in_out_material->cast_shadows = renderer->cast_shadows;
    in_out_material->receive_shadows = renderer->receive_shadows;
    in_out_material->sheen_color = renderer->sheen_color;
    in_out_material->sheen_roughness = renderer->sheen_roughness;
    return HENKA_SUCCESS;
}

const char* henka_scene_document_renderer_texture_path(
    const henka_scene_document_renderer* renderer, uint32_t bit)
{
    if (renderer == NULL) return NULL;
    switch (bit)
    {
        case HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR: return renderer->base_color_texture_path;
        case HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_NORMAL: return renderer->normal_texture_path;
        case HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_METALLIC_ROUGHNESS: return renderer->metallic_roughness_texture_path;
        case HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_OCCLUSION: return renderer->occlusion_texture_path;
        case HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_EMISSIVE: return renderer->emissive_texture_path;
        case HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_TRANSMISSION: return renderer->transmission_texture_path;
        case HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_THICKNESS: return renderer->thickness_texture_path;
        default: return NULL;
    }
}

bool henka_scene_document_native_triangle_collider_eligible(
    const henka_scene_document_object* object)
{
    return object && object->physics.body_type==HENKA_PHYSICS_BODY_STATIC &&
        !object->physics.is_trigger && object->source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH &&
        object->source.path[0] &&
        object->parent_id==HENKA_INVALID_SCENE_DOCUMENT_ID;
}

static henka_result henka_scene_document_validate_object(
    const henka_scene_document_object* object)
{
    const henka_scene_document_source* source;
    const henka_scene_document_renderer* renderer;
    const henka_scene_document_interaction* interaction;
    const henka_scene_document_physics* physics;
    const henka_scene_document_character_controller* character_controller;

    if (object == NULL || object->id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        !henka_scene_document_string_is_valid(
            object->name,
            HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES,
            true) ||
        !henka_scene_document_valid_transform(&object->transform))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    source = &object->source;
    if (source->kind < HENKA_SCENE_DOCUMENT_SOURCE_NONE ||
        source->kind > HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        source->primitive < HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX ||
        source->primitive > HENKA_SCENE_DOCUMENT_PRIMITIVE_PLANE ||
        source->asset_kind < HENKA_SCENE_DOCUMENT_ASSET_UNKNOWN ||
        source->asset_kind > HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        !henka_scene_document_finite_vec3(source->primitive_dimensions))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_scene_document_validate_path(
            source->path,
            source->kind == HENKA_SCENE_DOCUMENT_SOURCE_NONE ||
                source->kind == HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (source->kind == HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE &&
        (source->primitive_dimensions.x <= 0.0f ||
            source->primitive_dimensions.y <= 0.0f ||
            source->primitive_dimensions.z <= 0.0f))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if ((source->kind == HENKA_SCENE_DOCUMENT_SOURCE_NONE ||
            source->kind == HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE) &&
        source->path[0] != '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (source->kind == HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH &&
        source->path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_scene_document_validate_path(source->native_metadata_path,true)!=HENKA_SUCCESS ||
        (source->native_metadata_path[0] &&
            (source->kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
             strcmp(source->path,source->native_metadata_path)==0)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (source->kind == HENKA_SCENE_DOCUMENT_SOURCE_ASSET &&
        (source->path[0] == '\0' || source->asset_kind == HENKA_SCENE_DOCUMENT_ASSET_UNKNOWN))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (source->kind == HENKA_SCENE_DOCUMENT_SOURCE_ASSET &&
        source->asset_kind == HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
    {
        if (source->prefab_instance_root_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
            source->prefab_source_id == HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
            source->prefab_source_revision == 0U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (source->prefab_local_transform_override &&
            !henka_scene_document_valid_transform(
                &source->prefab_local_transform))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    else if (source->prefab_instance_root_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        source->prefab_source_id != HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        source->prefab_source_revision != 0U ||
        source->prefab_local_transform_override)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    renderer = &object->renderer;
    if (henka_scene_document_validate_path(renderer->material_path, true) != HENKA_SUCCESS ||
        renderer->material_type < HENKA_MATERIAL_TYPE_LIT ||
        (renderer->material_type > HENKA_MATERIAL_TYPE_VERTEX_COLOR &&
            renderer->material_type != HENKA_MATERIAL_TYPE_PARTICLE_SCATTER &&
            renderer->material_type != HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS) ||
        renderer->base_color_uv_set < 0 || renderer->base_color_uv_set > 1 ||
        renderer->normal_uv_set < 0 || renderer->normal_uv_set > 1 ||
        renderer->metallic_roughness_uv_set < 0 ||
            renderer->metallic_roughness_uv_set > 1 ||
        renderer->occlusion_uv_set < 0 || renderer->occlusion_uv_set > 1 ||
        renderer->emissive_uv_set < 0 || renderer->emissive_uv_set > 1 ||
        renderer->transmission_uv_set < 0 || renderer->transmission_uv_set > 1 ||
        renderer->thickness_uv_set < 0 || renderer->thickness_uv_set > 1 ||
        !henka_scene_document_finite_vec4(renderer->base_color) ||
        !henka_scene_document_finite_vec3(renderer->emissive) ||
        !henka_scene_document_finite_vec3(renderer->specular_color) ||
        !henka_scene_document_finite_vec3(renderer->attenuation_color) ||
        !henka_scene_document_finite_vec3(renderer->subsurface_color) ||
        !henka_scene_document_finite_vec3(renderer->sheen_color) ||
        !isfinite(renderer->metallic) || !isfinite(renderer->roughness) ||
        !isfinite(renderer->emissive_strength) ||
        !isfinite(renderer->specular_factor) || !isfinite(renderer->ior) ||
        !isfinite(renderer->transmission) || !isfinite(renderer->thickness) ||
        !isfinite(renderer->attenuation_distance) ||
        !isfinite(renderer->subsurface) || !isfinite(renderer->normal_scale) ||
        !isfinite(renderer->occlusion_strength) ||
        !isfinite(renderer->clearcoat) ||
        !isfinite(renderer->clearcoat_roughness) ||
        !isfinite(renderer->alpha_cutoff) ||
        !isfinite(renderer->sheen_roughness) ||
        renderer->metallic < 0.0f || renderer->metallic > 1.0f ||
        renderer->roughness < 0.0f || renderer->roughness > 1.0f ||
        renderer->emissive_strength < 0.0f ||
        renderer->specular_factor < 0.0f || renderer->specular_factor > 1.0f ||
        renderer->specular_color.x < 0.0f || renderer->specular_color.x > 1.0f ||
        renderer->specular_color.y < 0.0f || renderer->specular_color.y > 1.0f ||
        renderer->specular_color.z < 0.0f || renderer->specular_color.z > 1.0f ||
        renderer->ior < 1.0f || renderer->ior > 3.0f ||
        renderer->transmission < 0.0f || renderer->transmission > 1.0f ||
        renderer->thickness < 0.0f || renderer->thickness > 1.0f ||
        renderer->attenuation_distance <= 0.0f ||
            renderer->attenuation_distance > 1000000.0f ||
        renderer->attenuation_color.x < 0.0f || renderer->attenuation_color.x > 1.0f ||
        renderer->attenuation_color.y < 0.0f || renderer->attenuation_color.y > 1.0f ||
        renderer->attenuation_color.z < 0.0f || renderer->attenuation_color.z > 1.0f ||
        renderer->subsurface < 0.0f || renderer->subsurface > 1.0f ||
        renderer->subsurface_color.x < 0.0f || renderer->subsurface_color.x > 1.0f ||
        renderer->subsurface_color.y < 0.0f || renderer->subsurface_color.y > 1.0f ||
        renderer->subsurface_color.z < 0.0f || renderer->subsurface_color.z > 1.0f ||
        renderer->normal_scale < 0.0f || renderer->normal_scale > 4.0f ||
        renderer->occlusion_strength < 0.0f || renderer->occlusion_strength > 1.0f ||
        renderer->clearcoat < 0.0f || renderer->clearcoat > 1.0f ||
        renderer->clearcoat_roughness < 0.045f ||
            renderer->clearcoat_roughness > 1.0f ||
        renderer->alpha_cutoff < 0.0f || renderer->alpha_cutoff > 1.0f ||
        renderer->alpha_mode > HENKA_MATERIAL_ALPHA_BLENDED ||
        renderer->sheen_color.x < 0.0f || renderer->sheen_color.x > 1.0f ||
        renderer->sheen_color.y < 0.0f || renderer->sheen_color.y > 1.0f ||
        renderer->sheen_color.z < 0.0f || renderer->sheen_color.z > 1.0f ||
        renderer->sheen_roughness < 0.045f || renderer->sheen_roughness > 1.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* An explicit scalar override must be admissible by the runtime which
     * consumes it. Keep resource/identity checks separate and preserve
     * inactive legacy scalar snapshots without treating them as overrides. */
    if (renderer->material_override || renderer->material_type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS)
    {
        henka_material projected=henka_material_default();
        if (henka_scene_document_overlay_material_values(renderer,&projected)!=HENKA_SUCCESS ||
            henka_material_validate_values(&projected)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (renderer->material_type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS &&
        ((!renderer->material_override && renderer->material_path[0]=='\0') ||
         renderer->base_color_texture_path[0] || renderer->normal_texture_path[0] ||
         renderer->metallic_roughness_texture_path[0] || renderer->occlusion_texture_path[0] ||
         renderer->emissive_texture_path[0] || renderer->transmission_texture_path[0] ||
         renderer->thickness_texture_path[0]))
        return HENKA_ERROR_INVALID_ARGUMENT;

    if(renderer->material_type==HENKA_MATERIAL_TYPE_PARTICLE_SCATTER &&
        (!renderer->use_lighting || !renderer->depth_test || !renderer->double_sided ||
         renderer->cast_shadows || renderer->alpha_mode!=HENKA_MATERIAL_ALPHA_BLENDED ||
         renderer->metallic!=0.0f || renderer->specular_factor!=0.0f ||
         renderer->emissive_strength!=0.0f || renderer->transmission!=0.0f ||
         renderer->thickness!=0.0f || renderer->subsurface!=0.0f || renderer->clearcoat!=0.0f ||
         renderer->sheen_color.x!=0.0f || renderer->sheen_color.y!=0.0f || renderer->sheen_color.z!=0.0f ||
         renderer->normal_texture_path[0] || renderer->metallic_roughness_texture_path[0] ||
         renderer->occlusion_texture_path[0] || renderer->emissive_texture_path[0] ||
         renderer->transmission_texture_path[0] || renderer->thickness_texture_path[0]))
        return HENKA_ERROR_INVALID_ARGUMENT;

    {
        if ((renderer->texture_descriptor_mask & ~renderer->texture_override_mask) != 0U ||
            (renderer->texture_override_mask &
                ~HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_KNOWN_MASK) != 0U ||
            (renderer->texture_override_mask != 0U &&
                (!renderer->material_override || renderer->material_path[0] == '\0')))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        size_t slot = 0U;
        for (uint32_t bit = HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR;
             bit <= HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_THICKNESS; bit <<= 1U, ++slot)
        {
            const char* path = henka_scene_document_renderer_texture_path(renderer, bit);
            if (renderer->texture_descriptor_mask & bit)
            {
                const henka_texture_descriptor* d = &renderer->texture_descriptors[slot];
                const henka_texture_descriptor fallback = henka_texture_descriptor_default_color();
                henka_texture_descriptor canonical;
                if (!path || !path[0] || henka_texture_descriptor_normalize(d, &canonical) != HENKA_SUCCESS ||
                    !henka_texture_descriptor_equal(d, &canonical) || henka_texture_descriptor_equal(d, &fallback) ||
                    (d->anisotropy == 0.0f && signbit(d->anisotropy))) return HENKA_ERROR_INVALID_ARGUMENT;
            }
            if (path == NULL || henka_scene_document_validate_path(path, true) != HENKA_SUCCESS ||
                (path[0] != '\0' && (renderer->texture_override_mask & bit) == 0U))
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    if (henka_audio_emitter_config_validate(&object->audio) != HENKA_SUCCESS ||
        henka_scene_document_validate_path(
            object->audio.clip_path,
            !object->audio.enabled) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    interaction = &object->interaction;
    if ((interaction->proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID &&
         (interaction->enabled || interaction->proxy_parent_id!=object->parent_id ||
          interaction->proxy_parent_id==object->id)) ||
        !isfinite(interaction->max_distance) || interaction->max_distance < 0.0f ||
        !henka_scene_document_string_is_valid(
            interaction->prompt,
            HENKA_SCENE_DOCUMENT_MAX_PROMPT_BYTES,
            true))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    const henka_scene_document_hinged_door* door=&object->hinged_door;
    const double angle=hypot(hypot(door->rotation_local.x,door->rotation_local.y),door->rotation_local.z);
    if (!henka_scene_document_finite_vec3(door->hinge_local) ||
        !henka_scene_document_finite_vec3(door->rotation_local) ||
        (door->enabled ? (!interaction->enabled || object->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID ||
            !object->physics.enabled || object->physics.is_trigger ||
            object->physics.body_type!=HENKA_PHYSICS_BODY_KINEMATIC ||
            object->physics.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
            object->physics.collider_offset.x!=0 || object->physics.collider_offset.y!=0 ||
            object->physics.collider_offset.z!=0 || !door->duration_ticks || angle<=0 ||
            angle>6.28318530717958647692) :
            (door->duration_ticks || angle!=0 || door->hinge_local.x!=0 ||
                door->hinge_local.y!=0 || door->hinge_local.z!=0))) return HENKA_ERROR_INVALID_ARGUMENT;

    physics = &object->physics;
    if (physics->body_type < HENKA_PHYSICS_BODY_STATIC ||
        physics->body_type > HENKA_PHYSICS_BODY_KINEMATIC ||
        physics->shape < HENKA_PHYSICS_SHAPE_SPHERE ||
        (physics->shape > HENKA_PHYSICS_SHAPE_CAPSULE &&
            physics->shape != HENKA_PHYSICS_SHAPE_ORIENTED_BOX &&
            physics->shape != HENKA_PHYSICS_SHAPE_TRIANGLE_MESH) ||
        !henka_scene_document_finite_vec3(physics->collider_offset) ||
        !henka_scene_document_finite_vec3(physics->box_half_extents) ||
        !isfinite(physics->sphere_radius) ||
        !isfinite(physics->capsule_radius) ||
        !isfinite(physics->capsule_half_height) ||
        !isfinite(physics->mass) ||
        !isfinite(physics->material.restitution) ||
        !isfinite(physics->material.static_friction) ||
        !isfinite(physics->material.dynamic_friction) ||
        !isfinite(physics->material.linear_damping) ||
        !isfinite(physics->material.angular_damping))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    /* The collider belongs to the original native source. Scene Document
     * validates structural references only; project admission must prove
     * metadata is material-only before creating the body. */
    if (physics->shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH &&
        !henka_scene_document_native_triangle_collider_eligible(object))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (physics->enabled)
    {
        if (physics->shape != HENKA_PHYSICS_SHAPE_SPHERE &&
            physics->shape != HENKA_PHYSICS_SHAPE_BOX &&
            physics->shape != HENKA_PHYSICS_SHAPE_CAPSULE &&
            physics->shape != HENKA_PHYSICS_SHAPE_ORIENTED_BOX &&
            physics->shape != HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if ((physics->shape == HENKA_PHYSICS_SHAPE_SPHERE && physics->sphere_radius <= 0.0f) ||
            ((physics->shape == HENKA_PHYSICS_SHAPE_BOX ||
                physics->shape == HENKA_PHYSICS_SHAPE_ORIENTED_BOX) &&
                (physics->box_half_extents.x <= 0.0f ||
                    physics->box_half_extents.y <= 0.0f ||
                    physics->box_half_extents.z <= 0.0f)) ||
            (physics->shape == HENKA_PHYSICS_SHAPE_CAPSULE &&
                (physics->capsule_radius <= 0.0f ||
                    physics->capsule_half_height < 0.0f)) ||
            physics->mass < 0.0f ||
            (physics->body_type == HENKA_PHYSICS_BODY_DYNAMIC && physics->mass <= 0.0f) ||
            physics->material.restitution < 0.0f || physics->material.restitution > 1.0f ||
            physics->material.static_friction < 0.0f ||
            physics->material.dynamic_friction < 0.0f ||
            physics->material.linear_damping < 0.0f ||
            physics->material.angular_damping < 0.0f ||
            physics->layer == 0U || physics->mask == 0U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (physics->shape == HENKA_PHYSICS_SHAPE_ORIENTED_BOX)
        {
            henka_physics_collider_desc collider =
                henka_physics_collider_oriented_box(physics->box_half_extents);
            collider.offset = physics->collider_offset;
            collider.layer = physics->layer;
            collider.mask = physics->mask;
            collider.is_trigger = physics->is_trigger;
            /* Use the runtime geometry authority, not a second set of
             * authored limits. Reject invalid oriented geometry before
             * publishing, including scaled/offset numeric overflow. */
            if (henka_physics_collider_validate(collider, object->transform) != HENKA_SUCCESS)
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    character_controller = &object->character_controller;
    if (!isfinite(character_controller->radius) ||
        !isfinite(character_controller->half_height) ||
        !isfinite(character_controller->max_speed) ||
        !isfinite(character_controller->jump_speed) ||
        !isfinite(character_controller->acceleration) ||
        !isfinite(character_controller->deceleration) ||
        !isfinite(character_controller->air_control) ||
        !isfinite(character_controller->slope_limit_degrees) ||
        (character_controller->enabled &&
            (character_controller->radius <= 0.0f ||
                character_controller->half_height < 0.0f ||
                character_controller->max_speed <= 0.0f ||
                character_controller->jump_speed < 0.0f ||
                character_controller->acceleration < 0.0f ||
                character_controller->deceleration < 0.0f ||
                character_controller->air_control < 0.0f ||
                character_controller->air_control > 1.0f ||
                character_controller->slope_limit_degrees < 0.0f ||
                character_controller->slope_limit_degrees > 90.0f ||
                character_controller->layer == 0U ||
                character_controller->mask == 0U ||
                physics->enabled)))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_scene_document_validate_sprite2d(object) != HENKA_SUCCESS ||
        henka_scene_document_validate_tilemap2d(object) != HENKA_SUCCESS ||
        henka_scene_document_validate_player2d(object) != HENKA_SUCCESS ||
        henka_scene_document_validate_controller2d(object) != HENKA_SUCCESS ||
        henka_scene_document_validate_light2d(object) != HENKA_SUCCESS ||
        henka_scene_document_validate_particle2d(object) != HENKA_SUCCESS ||
        henka_scene_document_validate_passive_animation2d(object) != HENKA_SUCCESS ||
        (object->parallax2d_enabled && (!object->sprite2d.enabled || object->player2d.enabled ||
            object->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID || object->audio.enabled ||
            (object->interaction.enabled || object->interaction.proxy_parent_id!=0U) || object->behavior_count ||
            !(object->parallax2d_factor.x>=0 && object->parallax2d_factor.x<=4 &&
              object->parallax2d_factor.y>=0 && object->parallax2d_factor.y<=4))))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (object->parallax2d_enabled && (object->parallax2d_repeat_x || object->parallax2d_repeat_y))
    {
        henka_scene2d_transform planar;
        if (henka_scene2d_transform_decode(&object->transform,&planar)!=HENKA_SUCCESS ||
            planar.rotation_radians!=0) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->behavior_count > HENKA_SCENE_DOCUMENT_MAX_BEHAVIORS_PER_OBJECT)
    {
        return HENKA_ERROR_LIMIT;
    }
    for (size_t index = 0U; index < object->behavior_count; ++index)
    {
        if (henka_scene_document_validate_behavior(&object->behaviors[index]) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (size_t other_index = 0U; other_index < index; ++other_index)
        {
            if (object->behaviors[other_index].id == object->behaviors[index].id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_sprite2d_component(const henka_scene_document_object* object,
    uint64_t texture_key, henka_scene_sprite2d* out_sprite)
{
    if (object == NULL || !object->sprite2d.enabled || texture_key == 0U || out_sprite == NULL ||
        henka_scene_document_validate_object(object) != HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_scene_document_sprite2d* s = &object->sprite2d;
    *out_sprite = (henka_scene_sprite2d){s->region, s->tint, texture_key, 0U, s->layer, s->order};
    return HENKA_SUCCESS;
}

static henka_result henka_scene_document_validate_storage(
    const henka_scene_document_storage* storage)
{
    uint64_t maximum_id = 0U;
    size_t index;

    if (storage == NULL || storage->object_count > storage->object_capacity ||
        storage->object_count > UINT32_MAX || (storage->object_capacity!=0U)!= (storage->objects!=NULL) ||
        !henka_scene_document_scene_name_is_valid(storage->scene_name) ||
        (storage->next_id == 0U && storage->object_count == 0U) ||
        !henka_scene_document_valid_audio_listener(storage->audio_listener) ||
        !henka_scene_document_validate_environment_value(&storage->environment) ||
        !henka_scene_precipitation_is_valid(&storage->precipitation) ||
        weather_binding_validate(&storage->weather_binding)!=HENKA_SUCCESS ||
        henka_scene_render_settings_validate(&storage->render_settings) != HENKA_SUCCESS ||
        henka_scene_render_resources_validate(&storage->render_resources) != HENKA_SUCCESS ||
        henka_local_light_validate_extension(storage->extended_lights.entries,storage->extended_lights.count)!=HENKA_SUCCESS ||
        (storage->has_camera && !henka_camera_is_valid(&storage->camera)))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < storage->object_count; ++index)
    {
        size_t other_index;
        henka_result result = henka_scene_document_validate_object(&storage->objects[index]);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        if (storage->objects[index].id > maximum_id)
        {
            maximum_id = storage->objects[index].id;
        }
        for (size_t behavior_index = 0U;
             behavior_index < storage->objects[index].behavior_count;
             ++behavior_index)
        {
            const henka_scene_document_behavior_id behavior_id =
                storage->objects[index].behaviors[behavior_index].id;
            if (behavior_id == storage->objects[index].id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            if (behavior_id > maximum_id)
            {
                maximum_id = behavior_id;
            }
            for (size_t other_object_index = 0U;
                 other_object_index < index;
                 ++other_object_index)
            {
                if (storage->objects[other_object_index].id == behavior_id)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                for (size_t other_behavior_index = 0U;
                     other_behavior_index < storage->objects[other_object_index].behavior_count;
                     ++other_behavior_index)
                {
                    if (storage->objects[other_object_index].behaviors[other_behavior_index].id == behavior_id)
                    {
                        return HENKA_ERROR_INVALID_ARGUMENT;
                    }
                }
            }
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            if (storage->objects[other_index].id == storage->objects[index].id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (size_t behavior_index = 0U;
                 behavior_index < storage->objects[other_index].behavior_count;
                 ++behavior_index)
            {
                if (storage->objects[other_index].behaviors[behavior_index].id == storage->objects[index].id)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
        }
    }
    if (henka_scene_document_validate_parent_links(
            storage,
            HENKA_INVALID_SCENE_DOCUMENT_ID,
            HENKA_INVALID_SCENE_DOCUMENT_ID,
            false) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < storage->object_count; ++index)
    {
        const henka_scene_document_source* source =
            &storage->objects[index].source;
        size_t root_index = SIZE_MAX;
        size_t other_index;

        if (source->asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
        {
            continue;
        }
        for (other_index = 0U; other_index < storage->object_count; ++other_index)
        {
            if (storage->objects[other_index].id == source->prefab_instance_root_id)
            {
                root_index = other_index;
                break;
            }
        }
        if (root_index == SIZE_MAX ||
            storage->objects[root_index].source.asset_kind !=
                HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
            storage->objects[root_index].source.prefab_instance_root_id !=
                source->prefab_instance_root_id ||
            storage->objects[root_index].source.prefab_source_revision !=
                source->prefab_source_revision ||
            strcmp(storage->objects[root_index].source.path, source->path) != 0)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (source->prefab_local_transform_override &&
            storage->objects[root_index].id == storage->objects[index].id)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            const henka_scene_document_source* other_source =
                &storage->objects[other_index].source;
            if (other_source->asset_kind == HENKA_SCENE_DOCUMENT_ASSET_PREFAB &&
                other_source->prefab_instance_root_id ==
                    source->prefab_instance_root_id &&
                other_source->prefab_source_id == source->prefab_source_id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    if ((storage->next_id != 0U && storage->next_id <= maximum_id) ||
        (storage->next_id == 0U && maximum_id != UINT64_MAX))
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    return HENKA_SUCCESS;
}

henka_scene_document_object henka_scene_document_object_default(void)
{
    henka_scene_document_object object;
    memset(&object, 0, sizeof(object));
    object.parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    object.visible = true;
    object.transform = henka_transform_identity();
    object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_NONE;
    object.source.primitive = HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    object.source.primitive_dimensions = (henka_vec3){1.0f, 1.0f, 1.0f};
    object.source.prefab_local_transform = henka_transform_identity();
    object.renderer.enabled = true;
    object.renderer.material_type = HENKA_MATERIAL_TYPE_LIT;
    object.renderer.base_color = (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f};
    object.renderer.roughness = 0.5f;
    object.renderer.specular_factor = 1.0f;
    object.renderer.specular_color = (henka_vec3){1.0f, 1.0f, 1.0f};
    object.renderer.ior = 1.5f;
    object.renderer.attenuation_distance = 10000.0f;
    object.renderer.attenuation_color = (henka_vec3){1.0f, 1.0f, 1.0f};
    object.renderer.subsurface_color = (henka_vec3){1.0f, 1.0f, 1.0f};
    object.renderer.normal_scale = 1.0f;
    object.renderer.occlusion_strength = 1.0f;
    object.renderer.clearcoat_roughness = 0.2f;
    object.renderer.alpha_cutoff = 0.5f;
    object.renderer.alpha_mode = HENKA_MATERIAL_ALPHA_OPAQUE;
    object.renderer.use_lighting = true;
    object.renderer.depth_test = true;
    object.renderer.cast_shadows = true;
    object.renderer.receive_shadows = true;
    object.renderer.sheen_roughness = 0.5f;
    object.interaction.max_distance = 0.0f;
    object.physics.body_type = HENKA_PHYSICS_BODY_STATIC;
    object.physics.shape = HENKA_PHYSICS_SHAPE_BOX;
    object.physics.sphere_radius = 0.5f;
    object.physics.capsule_radius = 0.5f;
    object.physics.capsule_half_height = 0.75f;
    object.physics.box_half_extents = (henka_vec3){0.5f, 0.5f, 0.5f};
    object.physics.material = (henka_physics_material){0.0f, 0.5f, 0.5f, 0.0f, 0.0f};
    object.physics.layer = 1U;
    object.physics.mask = HENKA_PHYSICS_ALL_LAYERS;
    object.character_controller =
        henka_scene_document_character_controller_default();
    object.audio = henka_audio_emitter_config_default();
    return object;
}

henka_scene_document_character_controller
henka_scene_document_character_controller_default(void)
{
    return (henka_scene_document_character_controller){
        false,
        0.5f,
        0.75f,
        3.0f,
        4.0f,
        0.0f,
        0.0f,
        1.0f,
        45.0f,
        1U,
        HENKA_PHYSICS_ALL_LAYERS};
}

henka_scene_document_behavior henka_scene_document_behavior_default(void)
{
    henka_scene_document_behavior behavior;
    memset(&behavior, 0, sizeof(behavior));
    behavior.enabled = true;
    behavior.language = HENKA_SCRIPT_LANGUAGE_NONE;
    return behavior;
}

static size_t henka_scene_document_find_index(
    const henka_scene_document_storage* storage,
    henka_scene_document_id id)
{
    size_t index;
    if (storage == NULL || id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        return SIZE_MAX;
    }
    for (index = 0U; index < storage->object_count; ++index)
    {
        if (storage->objects[index].id == id)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static size_t henka_scene_document_find_behavior_index(
    const henka_scene_document_object* object,
    henka_scene_document_behavior_id behavior_id)
{
    size_t index;
    if (object == NULL || behavior_id == HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID)
    {
        return SIZE_MAX;
    }
    for (index = 0U; index < object->behavior_count; ++index)
    {
        if (object->behaviors[index].id == behavior_id)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static bool henka_scene_document_id_is_used(
    const henka_scene_document_storage* storage,
    uint64_t id)
{
    size_t object_index;
    if (storage == NULL || id == 0U)
    {
        return true;
    }
    for (object_index = 0U; object_index < storage->object_count; ++object_index)
    {
        const henka_scene_document_object* object = &storage->objects[object_index];
        if (object->id == id)
        {
            return true;
        }
        for (size_t behavior_index = 0U; behavior_index < object->behavior_count; ++behavior_index)
        {
            if (object->behaviors[behavior_index].id == id)
            {
                return true;
            }
        }
    }
    return false;
}

henka_result henka_scene_document_create(henka_scene_document** out_document)
{
    henka_scene_document* document;
    if (out_document == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_document = NULL;
    document = (henka_scene_document*)henka_calloc(1U, sizeof(*document));
    if (document == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    document->storage = (henka_scene_document_storage*)henka_calloc(1U, sizeof(*document->storage));
    if (document->storage == NULL)
    {
        henka_free(document);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    document->storage->next_id = 1U;
    memcpy(
        document->storage->scene_name,
        HENKA_SCENE_DOCUMENT_DEFAULT_NAME,
        sizeof(HENKA_SCENE_DOCUMENT_DEFAULT_NAME));
    document->storage->audio_listener = henka_audio_listener_default();
    document->storage->environment = henka_scene_document_environment_default();
    document->storage->render_settings = henka_scene_render_settings_default();
    document->storage->render_resources = henka_scene_render_resources_default();
    *out_document = document;
    return HENKA_SUCCESS;
}

void henka_scene_document_destroy(henka_scene_document* document)
{
    if (document == NULL)
    {
        return;
    }
    henka_scene_document_retire_storage(document->storage);
    henka_free(document);
}

henka_result henka_scene_document_clear(henka_scene_document* document)
{
    if (document == NULL || document->storage == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_free(document->storage->extended_lights.entries);
    henka_free(document->storage->objects);
    memset(document->storage, 0, sizeof(*document->storage));
    document->storage->next_id = 1U;
    memcpy(
        document->storage->scene_name,
        HENKA_SCENE_DOCUMENT_DEFAULT_NAME,
        sizeof(HENKA_SCENE_DOCUMENT_DEFAULT_NAME));
    document->storage->audio_listener = henka_audio_listener_default();
    document->storage->environment = henka_scene_document_environment_default();
    document->storage->render_settings = henka_scene_render_settings_default();
    document->storage->render_resources = henka_scene_render_resources_default();
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_name(
    const henka_scene_document* document,
    char* out_name,
    size_t out_capacity)
{
    const size_t name_length = document == NULL || document->storage == NULL
        ? 0U
        : henka_scene_document_bounded_length(
            document->storage->scene_name,
            sizeof(document->storage->scene_name));

    if (document == NULL || document->storage == NULL || out_name == NULL ||
        out_capacity == 0U || name_length >= sizeof(document->storage->scene_name))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (out_capacity <= name_length)
    {
        return HENKA_ERROR_LIMIT;
    }
    memcpy(out_name, document->storage->scene_name, name_length + 1U);
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_set_name(
    henka_scene_document* document,
    const char* name)
{
    const size_t name_length = henka_scene_document_bounded_length(
        name,
        HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES);

    if (document == NULL || document->storage == NULL ||
        !henka_scene_document_scene_name_is_valid(name))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (strcmp(document->storage->scene_name, name) == 0)
    {
        return HENKA_SUCCESS;
    }
    memset(document->storage->scene_name, 0, sizeof(document->storage->scene_name));
    memcpy(document->storage->scene_name, name, name_length);
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_copy(
    henka_scene_document* destination,
    const henka_scene_document* source)
{
    henka_scene_document_storage* replacement;
    henka_scene_document_storage* previous;

    if (destination == NULL || destination->storage == NULL ||
        source == NULL || source->storage == NULL ||
        henka_scene_document_validate(source) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (destination == source)
    {
        return HENKA_SUCCESS;
    }
    replacement = (henka_scene_document_storage*)henka_calloc(
        1U, sizeof(*replacement));
    if (replacement == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    *replacement = *source->storage;
    replacement->extended_lights=(henka_local_light_extension){0};
    replacement->objects=NULL;replacement->object_capacity=0U;
    henka_result result=HENKA_SUCCESS;
    if(source->storage->object_count)
    {
        /* The source is already validated: exact-size clones avoid doubling
         * residency when a scene has just exceeded a growth boundary. */
        size_t bytes;
        if(!henka_checked_size_multiply(source->storage->object_count,sizeof(*replacement->objects),&bytes))
            result=HENKA_ERROR_LIMIT;
        else
        {
            replacement->objects=henka_malloc(bytes);
            if(!replacement->objects)result=HENKA_ERROR_OUT_OF_MEMORY;
            else
            {
                replacement->object_capacity=source->storage->object_count;
                memcpy(replacement->objects,source->storage->objects,bytes);
            }
        }
    }
    if(result==HENKA_SUCCESS)
        result=henka_local_light_copy(&replacement->extended_lights,&source->storage->extended_lights);
    if(result!=HENKA_SUCCESS){henka_scene_document_retire_storage(replacement);return result;}
    previous = destination->storage;
    destination->storage = replacement;
    henka_scene_document_retire_storage(previous);
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_swap_contents(
    henka_scene_document* destination,
    henka_scene_document* prepared_source)
{
    henka_scene_document_storage* storage;

    if (destination == NULL || destination->storage == NULL ||
        prepared_source == NULL || prepared_source->storage == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (destination == prepared_source)
    {
        return HENKA_SUCCESS;
    }
    if (henka_scene_document_validate(destination) != HENKA_SUCCESS ||
        henka_scene_document_validate(prepared_source) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    storage = destination->storage;
    destination->storage = prepared_source->storage;
    prepared_source->storage = storage;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_reserve_object_capacity(henka_scene_document* document,size_t capacity)
{
    if(!document||!document->storage)return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_scene_document_reserve_objects(document->storage,capacity);
}

size_t henka_scene_document_get_object_count(const henka_scene_document* document)
{
    return document == NULL || document->storage == NULL ? 0U : document->storage->object_count;
}

henka_result henka_scene_document_get_link_info_at(
    const henka_scene_document* document,size_t index,
    henka_scene_document_link_info* out_info)
{
    if (document == NULL || document->storage == NULL || out_info == NULL ||
        index >= document->storage->object_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_scene_document_object* object=&document->storage->objects[index];
    const henka_scene_document_link_info info={
        object->id,object->parent_id,object->interaction.proxy_parent_id,
        object->interaction.enabled,
        object->sprite2d.enabled || object->tilemap2d.enabled ||
            object->light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE};
    *out_info=info;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_link_info(
    const henka_scene_document* document,henka_scene_document_id id,
    henka_scene_document_link_info* out_info)
{
    const size_t index=henka_scene_document_find_index(
        document==NULL?NULL:document->storage,id);
    if (index==SIZE_MAX) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_scene_document_get_link_info_at(document,index,out_info);
}

henka_result henka_scene_document_get_object_at(
    const henka_scene_document* document,
    size_t index,
    henka_scene_document_object* out_object)
{
    if (document == NULL || document->storage == NULL || out_object == NULL ||
        index >= document->storage->object_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_object = document->storage->objects[index];
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_object(
    const henka_scene_document* document,
    henka_scene_document_id id,
    henka_scene_document_object* out_object)
{
    const size_t index = henka_scene_document_find_index(
        document == NULL ? NULL : document->storage,
        id);
    if (index == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_scene_document_get_object_at(document, index, out_object);
}

henka_result henka_scene_document_add_object(
    henka_scene_document* document,
    const henka_scene_document_object* object,
    henka_scene_document_id* out_id)
{
    henka_scene_document_object candidate;
    henka_result result;
    uint64_t next_id;
    size_t behavior_index;

    if (document == NULL || document->storage == NULL || object == NULL || out_id == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (document->storage->next_id == 0U)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (object->behavior_count>HENKA_SCENE_DOCUMENT_MAX_BEHAVIORS_PER_OBJECT) return HENKA_ERROR_LIMIT;
    candidate = *object;
    next_id = document->storage->next_id;
    if (candidate.id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        candidate.id = next_id;
        if (candidate.id == 0U)
        {
            return HENKA_ERROR_LIMIT;
        }
        next_id = candidate.id == UINT64_MAX ? 0U : candidate.id + 1U;
    }
    else if (henka_scene_document_id_is_used(document->storage, candidate.id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    else if (candidate.id >= next_id)
    {
        next_id = candidate.id == UINT64_MAX ? 0U : candidate.id + 1U;
    }
    if (candidate.parent_id == candidate.id)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (candidate.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        const size_t parent_index = henka_scene_document_find_index(document->storage, candidate.parent_id);
        if (parent_index == SIZE_MAX || henka_scene_parent_transform_validate(
                document->storage->objects[parent_index].transform) != HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (behavior_index = 0U; behavior_index < candidate.behavior_count; ++behavior_index)
    {
        henka_scene_document_behavior* behavior = &candidate.behaviors[behavior_index];
        if (behavior->id == HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID)
        {
            behavior->id = next_id;
            if (behavior->id == 0U)
            {
                return HENKA_ERROR_LIMIT;
            }
            next_id = behavior->id == UINT64_MAX ? 0U : behavior->id + 1U;
        }
        else
        {
            if (behavior->id == candidate.id ||
                henka_scene_document_id_is_used(document->storage, behavior->id))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (size_t other_behavior_index = 0U;
                 other_behavior_index < behavior_index;
                 ++other_behavior_index)
            {
                if (candidate.behaviors[other_behavior_index].id == behavior->id)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
            if (behavior->id >= next_id && next_id != 0U)
            {
                next_id = behavior->id == UINT64_MAX ? 0U : behavior->id + 1U;
            }
        }
    }
    result = henka_scene_document_validate_object(&candidate);
    if (result == HENKA_SUCCESS) result = henka_scene_transform_validate(candidate.transform);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (candidate.sprite2d.enabled)
    {
        henka_texture_descriptor canonical;
        if (henka_texture_descriptor_normalize(&candidate.sprite2d.descriptor, &canonical) != HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        candidate.sprite2d.descriptor = canonical;
    }
    else candidate.sprite2d = (henka_scene_document_sprite2d){0};
    if (!candidate.tilemap2d.enabled) candidate.tilemap2d=(henka_scene_document_tilemap2d){0};
    if (!candidate.player2d.enabled) candidate.player2d=(henka_scene_document_player2d){0};
    if (!candidate.controller2d.enabled) candidate.controller2d=(henka_scene_document_controller2d){0};
    if (!candidate.player2d.camera_profile_enabled) candidate.player2d.camera_profile=(henka_camera2d_profile){0};
    else
    {
        if (!candidate.player2d.camera_profile.bounded) candidate.player2d.camera_profile.bounds=(henka_camera2d_bounds){0};
        if (!candidate.player2d.camera_profile.pixel_aligned)
        {
            candidate.player2d.camera_profile.pixels_per_unit=0;
            candidate.player2d.camera_profile.integer_zoom=0;
        }
    }
    if (!candidate.parallax2d_enabled)
    {
        candidate.parallax2d_factor=(henka_vec2){0};
        candidate.parallax2d_repeat_x=false;candidate.parallax2d_repeat_y=false;
    }
    henka_scene_document_normalize_light2d(&candidate.light2d);
    if (!candidate.animation2d_enabled)
    {
        memset(candidate.animation2d_path,0,sizeof(candidate.animation2d_path));
        candidate.animation2d_initial_state=0;candidate.animation2d_flags=0;
    }
    if (!candidate.particle2d_enabled)
    {
        candidate.particle2d=(henka_particle2d_config){0};
        candidate.particle2d_activation=HENKA_PARTICLE2D_AUTOSTART;candidate.particle2d_event_id=0U;
    }
    if(document->storage->object_count>=UINT32_MAX)return HENKA_ERROR_LIMIT;
    result=henka_scene_document_reserve_objects(document->storage,document->storage->object_count+1U);
    if(result!=HENKA_SUCCESS)return result;
    document->storage->objects[document->storage->object_count++] = candidate;
    document->storage->next_id = next_id;
    *out_id = candidate.id;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_duplicate_object(
    henka_scene_document* document,
    henka_scene_document_id source_id,
    henka_scene_document_id* out_id)
{
    henka_scene_document_object candidate;
    henka_result result = henka_scene_document_get_object(document, source_id, &candidate);
    size_t behavior_index;
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    candidate.id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    for (behavior_index = 0U; behavior_index < candidate.behavior_count; ++behavior_index)
    {
        candidate.behaviors[behavior_index].id = HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID;
    }
    return henka_scene_document_add_object(document, &candidate, out_id);
}

henka_result henka_scene_document_set_object(
    henka_scene_document* document,
    const henka_scene_document_object* object)
{
    const size_t index = henka_scene_document_find_index(
        document == NULL ? NULL : document->storage,
        object == NULL ? HENKA_INVALID_SCENE_DOCUMENT_ID : object->id);
    henka_result result;
    if (index == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (document->storage->objects[index].interaction.proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID &&
        object->parent_id!=document->storage->objects[index].parent_id &&
        object->interaction.proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
        return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_scene_document_validate_object(object);
    if (result == HENKA_SUCCESS) result = henka_scene_transform_validate(object->transform);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (object->parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        const size_t parent_index = henka_scene_document_find_index(document->storage, object->parent_id);
        if (parent_index == SIZE_MAX || henka_scene_parent_transform_validate(
                document->storage->objects[parent_index].transform) != HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t other_index = 0U;
         other_index < document->storage->object_count;
         ++other_index)
    {
        const henka_scene_document_object* other = &document->storage->objects[other_index];
        if (other->parent_id == object->id &&
            henka_scene_parent_transform_validate(object->transform) != HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (other_index == index)
        {
            continue;
        }
        for (size_t behavior_index = 0U;
             behavior_index < object->behavior_count;
             ++behavior_index)
        {
            const henka_scene_document_behavior_id behavior_id = object->behaviors[behavior_index].id;
            if (behavior_id == other->id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (size_t other_behavior_index = 0U;
                 other_behavior_index < other->behavior_count;
                 ++other_behavior_index)
            {
                if (behavior_id == other->behaviors[other_behavior_index].id)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
        }
        for (size_t other_behavior_index = 0U;
             other_behavior_index < other->behavior_count;
             ++other_behavior_index)
        {
            if (object->id == other->behaviors[other_behavior_index].id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    if (henka_scene_document_validate_parent_links(
            document->storage,
            object->id,
            object->parent_id,
            true) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_scene_document_object candidate = *object;
    if (candidate.sprite2d.enabled)
    {
        henka_texture_descriptor canonical;
        if (henka_texture_descriptor_normalize(&candidate.sprite2d.descriptor, &canonical) != HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        candidate.sprite2d.descriptor = canonical;
    }
    else candidate.sprite2d = (henka_scene_document_sprite2d){0};
    if (!candidate.tilemap2d.enabled) candidate.tilemap2d=(henka_scene_document_tilemap2d){0};
    if (!candidate.player2d.enabled) candidate.player2d=(henka_scene_document_player2d){0};
    if (!candidate.controller2d.enabled) candidate.controller2d=(henka_scene_document_controller2d){0};
    if (!candidate.player2d.camera_profile_enabled) candidate.player2d.camera_profile=(henka_camera2d_profile){0};
    else
    {
        if (!candidate.player2d.camera_profile.bounded) candidate.player2d.camera_profile.bounds=(henka_camera2d_bounds){0};
        if (!candidate.player2d.camera_profile.pixel_aligned)
        {
            candidate.player2d.camera_profile.pixels_per_unit=0;
            candidate.player2d.camera_profile.integer_zoom=0;
        }
    }
    if (!candidate.parallax2d_enabled)
    {
        candidate.parallax2d_factor=(henka_vec2){0};
        candidate.parallax2d_repeat_x=false;candidate.parallax2d_repeat_y=false;
    }
    henka_scene_document_normalize_light2d(&candidate.light2d);
    if (!candidate.animation2d_enabled)
    {
        memset(candidate.animation2d_path,0,sizeof(candidate.animation2d_path));
        candidate.animation2d_initial_state=0;candidate.animation2d_flags=0;
    }
    if (!candidate.particle2d_enabled)
    {
        candidate.particle2d=(henka_particle2d_config){0};
        candidate.particle2d_activation=HENKA_PARTICLE2D_AUTOSTART;candidate.particle2d_event_id=0U;
    }
    document->storage->objects[index] = candidate;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_remove_object(
    henka_scene_document* document,
    henka_scene_document_id id)
{
    const size_t index = henka_scene_document_find_index(
        document == NULL ? NULL : document->storage,
        id);
    if (index == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t child_index = 0U;
         child_index < document->storage->object_count;
         ++child_index)
    {
        if (document->storage->objects[child_index].parent_id == id)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    if (index + 1U < document->storage->object_count)
    {
        memmove(
            &document->storage->objects[index],
            &document->storage->objects[index + 1U],
            (document->storage->object_count - index - 1U) * sizeof(document->storage->objects[0]));
    }
    --document->storage->object_count;
    memset(
        &document->storage->objects[document->storage->object_count],
        0,
        sizeof(document->storage->objects[0]));
    return HENKA_SUCCESS;
}

size_t henka_scene_document_get_behavior_count(
    const henka_scene_document* document,
    henka_scene_document_id object_id)
{
    const size_t object_index = henka_scene_document_find_index(
        document == NULL ? NULL : document->storage,
        object_id);
    return object_index == SIZE_MAX ? 0U : document->storage->objects[object_index].behavior_count;
}

henka_result henka_scene_document_get_behavior_at(
    const henka_scene_document* document,
    henka_scene_document_id object_id,
    size_t index,
    henka_scene_document_behavior* out_behavior)
{
    const size_t object_index = henka_scene_document_find_index(
        document == NULL ? NULL : document->storage,
        object_id);
    if (object_index == SIZE_MAX || out_behavior == NULL ||
        index >= document->storage->objects[object_index].behavior_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_behavior = document->storage->objects[object_index].behaviors[index];
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_behavior(
    const henka_scene_document* document,
    henka_scene_document_id object_id,
    henka_scene_document_behavior_id behavior_id,
    henka_scene_document_behavior* out_behavior)
{
    const size_t object_index = henka_scene_document_find_index(
        document == NULL ? NULL : document->storage,
        object_id);
    const size_t behavior_index = object_index == SIZE_MAX
        ? SIZE_MAX
        : henka_scene_document_find_behavior_index(
            &document->storage->objects[object_index],
            behavior_id);
    if (behavior_index == SIZE_MAX || out_behavior == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_behavior = document->storage->objects[object_index].behaviors[behavior_index];
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_add_behavior(
    henka_scene_document* document,
    henka_scene_document_id object_id,
    const henka_scene_document_behavior* behavior,
    henka_scene_document_behavior_id* out_behavior_id)
{
    const size_t object_index = henka_scene_document_find_index(
        document == NULL ? NULL : document->storage,
        object_id);
    henka_scene_document_behavior candidate;
    uint64_t next_id;

    if (object_index == SIZE_MAX || behavior == NULL || out_behavior_id == NULL ||
        (document->storage->objects[object_index].tilemap2d.enabled ||
         document->storage->objects[object_index].player2d.enabled ||
         document->storage->objects[object_index].parallax2d_enabled ||
         document->storage->objects[object_index].particle2d_enabled ||
         document->storage->objects[object_index].light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (document->storage->objects[object_index].behavior_count >=
        HENKA_SCENE_DOCUMENT_MAX_BEHAVIORS_PER_OBJECT)
    {
        return HENKA_ERROR_LIMIT;
    }
    candidate = *behavior;
    next_id = document->storage->next_id;
    if (candidate.id == HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID)
    {
        if (next_id == 0U)
        {
            return HENKA_ERROR_LIMIT;
        }
        candidate.id = next_id;
        next_id = candidate.id == UINT64_MAX ? 0U : candidate.id + 1U;
    }
    else
    {
        if (candidate.id == object_id ||
            henka_scene_document_id_is_used(document->storage, candidate.id))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (next_id != 0U && candidate.id >= next_id)
        {
            next_id = candidate.id == UINT64_MAX ? 0U : candidate.id + 1U;
        }
    }
    if (henka_scene_document_validate_behavior(&candidate) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document->storage->objects[object_index].behaviors[
        document->storage->objects[object_index].behavior_count++] = candidate;
    document->storage->next_id = next_id;
    *out_behavior_id = candidate.id;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_set_behavior(
    henka_scene_document* document,
    henka_scene_document_id object_id,
    const henka_scene_document_behavior* behavior)
{
    const size_t object_index = henka_scene_document_find_index(
        document == NULL ? NULL : document->storage,
        object_id);
    const size_t behavior_index = object_index == SIZE_MAX || behavior == NULL
        ? SIZE_MAX
        : henka_scene_document_find_behavior_index(
            &document->storage->objects[object_index],
            behavior->id);
    if (behavior_index == SIZE_MAX ||
        henka_scene_document_validate_behavior(behavior) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document->storage->objects[object_index].behaviors[behavior_index] = *behavior;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_remove_behavior(
    henka_scene_document* document,
    henka_scene_document_id object_id,
    henka_scene_document_behavior_id behavior_id)
{
    const size_t object_index = henka_scene_document_find_index(
        document == NULL ? NULL : document->storage,
        object_id);
    const size_t behavior_index = object_index == SIZE_MAX
        ? SIZE_MAX
        : henka_scene_document_find_behavior_index(
            &document->storage->objects[object_index],
            behavior_id);
    henka_scene_document_object* object;
    if (behavior_index == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    object = &document->storage->objects[object_index];
    if (behavior_index + 1U < object->behavior_count)
    {
        memmove(
            &object->behaviors[behavior_index],
            &object->behaviors[behavior_index + 1U],
            (object->behavior_count - behavior_index - 1U) * sizeof(object->behaviors[0]));
    }
    --object->behavior_count;
    memset(&object->behaviors[object->behavior_count], 0, sizeof(object->behaviors[0]));
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_set_audio_listener(
    henka_scene_document* document,
    henka_audio_listener listener)
{
    if (document == NULL || document->storage == NULL ||
        !henka_scene_document_valid_audio_listener(listener))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document->storage->audio_listener = listener;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_audio_listener(
    const henka_scene_document* document,
    henka_audio_listener* out_listener)
{
    if (document == NULL || document->storage == NULL || out_listener == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_listener = document->storage->audio_listener;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_set_environment(
    henka_scene_document* document,
    henka_scene_environment_desc environment)
{
    henka_scene_document_environment_value value;

    if (document == NULL || document->storage == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (environment.hdr_texture != NULL)
    {
        return HENKA_ERROR_ASSET_SOURCE;
    }
    value = henka_scene_document_environment_from_runtime(environment);
    if (!henka_scene_document_validate_environment_value(&value))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document->storage->environment = value;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_environment(
    const henka_scene_document* document,
    henka_scene_environment_desc* out_environment)
{
    if (document == NULL || document->storage == NULL || out_environment == NULL ||
        !henka_scene_document_validate_environment_value(&document->storage->environment))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_environment = henka_scene_document_environment_to_runtime(
        &document->storage->environment);
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_set_precipitation(henka_scene_document* document,
    henka_scene_precipitation_desc precipitation)
{
    if(!document || !document->storage || !henka_scene_precipitation_is_valid(&precipitation))
        return HENKA_ERROR_INVALID_ARGUMENT;
    document->storage->precipitation=precipitation;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_precipitation(const henka_scene_document* document,
    henka_scene_precipitation_desc* out_precipitation)
{
    if(!document || !document->storage || !out_precipitation ||
        !henka_scene_precipitation_is_valid(&document->storage->precipitation))
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_precipitation=document->storage->precipitation;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_bind_weather(henka_scene_document* document,
    const char* project_root,const char* relative_path,uint64_t tick)
{
    if(!document||!document->storage||!relative_path) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_document_weather_binding binding={0};
    const size_t length=strlen(relative_path);
    if(length>=sizeof(binding.relative_path)) return HENKA_ERROR_LIMIT;
    memcpy(binding.relative_path,relative_path,length+1U);
    binding.initial_tick=tick;
    henka_result r=weather_binding_validate(&binding);
    if(r!=HENKA_SUCCESS) return r;
    if(length)
    {
        henka_scene_weather_state sample;
        if(document->storage->environment.mode!=HENKA_SCENE_ENVIRONMENT_PROCEDURAL||
            document->storage->environment.time_of_day_enabled) return HENKA_ERROR_INVALID_STATE;
        r=weather_binding_sample(&binding,project_root,&sample,NULL,NULL);
        if(r!=HENKA_SUCCESS) return r;
        document->storage->environment.clouds=sample.clouds;
        document->storage->environment.aerial_perspective_density=sample.aerial_perspective_density;
        document->storage->precipitation=sample.precipitation;
    }
    document->storage->weather_binding=binding;
    return HENKA_SUCCESS;
}
henka_result henka_scene_document_get_weather_binding(const henka_scene_document* document,
    henka_scene_document_weather_binding* out_binding)
{
    if(!document||!document->storage||!out_binding) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_binding=document->storage->weather_binding;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_load_bound_weather_track(const henka_scene_document* document,
    const char* project_root,henka_weather_track* out_track)
{
    if(!document||!document->storage||!project_root||!out_track) return HENKA_ERROR_INVALID_ARGUMENT;
    return weather_binding_verify(document->storage,project_root,out_track);
}

henka_result henka_scene_document_set_render_settings(
    henka_scene_document* document,
    henka_scene_render_settings settings)
{
    if (document == NULL || document->storage == NULL ||
        henka_scene_render_settings_validate(&settings) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    settings.light_direction = henka_vec3_normalize(settings.light_direction);
    document->storage->render_settings = settings;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_render_settings(
    const henka_scene_document* document,
    henka_scene_render_settings* out_settings)
{
    if (out_settings != NULL)
    {
        memset(out_settings, 0, sizeof(*out_settings));
    }
    if (document == NULL || document->storage == NULL || out_settings == NULL ||
        henka_scene_render_settings_validate(&document->storage->render_settings) !=
            HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_settings = document->storage->render_settings;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_extended_lights(const henka_scene_document* d,
    const henka_scene_light_entry** out_entries,size_t* out_count)
{
    if(out_entries)*out_entries=NULL;
    if(out_count)*out_count=0;
    if(!d||!d->storage||!out_entries||!out_count)return HENKA_ERROR_INVALID_ARGUMENT;
    *out_entries=d->storage->extended_lights.entries;*out_count=d->storage->extended_lights.count;return HENKA_SUCCESS;
}
henka_result henka_scene_document_set_extended_lights(henka_scene_document* d,
    const henka_scene_light_entry* entries,size_t count)
{
    if(!d||!d->storage)return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_local_light_replace(&d->storage->extended_lights,entries,count);
}
henka_result henka_scene_document_get_light(const henka_scene_document* d,uint32_t i,henka_scene_light_desc* out)
{
    if(!d||!d->storage||!out)return HENKA_ERROR_INVALID_ARGUMENT;
    if(i>=HENKA_SCENE_MAX_LOCAL_LIGHTS)return henka_local_light_get(&d->storage->extended_lights,i,out);
    if(!d->storage->render_resources.local_light_active[i])return HENKA_ERROR_INVALID_ARGUMENT;
    *out=d->storage->render_resources.local_lights[i];return HENKA_SUCCESS;
}
henka_result henka_scene_document_add_light(henka_scene_document* d,henka_scene_light_desc light,uint32_t* out)
{
    if(out)*out=UINT32_MAX;
    if(!d||!d->storage||!out||henka_scene_validate_light(&light)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
    for(uint32_t i=0;i<HENKA_SCENE_MAX_LOCAL_LIGHTS;++i)if(!d->storage->render_resources.local_light_active[i]){
        d->storage->render_resources.local_lights[i]=light;d->storage->render_resources.local_light_active[i]=true;*out=i;return HENKA_SUCCESS;
    }
    uint32_t id=henka_local_light_next(&d->storage->extended_lights);
    if(id==UINT32_MAX)return HENKA_ERROR_LIMIT;
    henka_result r=henka_local_light_insert(&d->storage->extended_lights,id,light);
    if(r==HENKA_SUCCESS)*out=id;
    return r;
}
henka_result henka_scene_document_update_light(henka_scene_document* d,uint32_t i,henka_scene_light_desc light)
{
    if(!d||!d->storage||henka_scene_validate_light(&light)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
    if(i>=HENKA_SCENE_MAX_LOCAL_LIGHTS)return henka_local_light_update(&d->storage->extended_lights,i,light);
    if(!d->storage->render_resources.local_light_active[i])return HENKA_ERROR_INVALID_ARGUMENT;
    d->storage->render_resources.local_lights[i]=light;return HENKA_SUCCESS;
}
henka_result henka_scene_document_remove_light(henka_scene_document* d,uint32_t i)
{
    if(!d||!d->storage)return HENKA_ERROR_INVALID_ARGUMENT;
    if(i>=HENKA_SCENE_MAX_LOCAL_LIGHTS)return henka_local_light_remove(&d->storage->extended_lights,i);
    if(!d->storage->render_resources.local_light_active[i])return HENKA_ERROR_INVALID_ARGUMENT;
    memset(&d->storage->render_resources.local_lights[i],0,sizeof(d->storage->render_resources.local_lights[i]));
    d->storage->render_resources.local_light_active[i]=false;return HENKA_SUCCESS;
}
henka_result henka_scene_document_set_render_resources(
    henka_scene_document* document,
    henka_scene_render_resources resources)
{
    henka_scene_render_resources normalized = henka_scene_render_resources_default();
    uint32_t index;

    if (document == NULL || document->storage == NULL ||
        henka_scene_render_resources_validate(&resources) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < HENKA_SCENE_MAX_LOCAL_LIGHTS; ++index)
    {
        if (resources.local_light_active[index])
        {
            normalized.local_light_active[index] = true;
            normalized.local_lights[index] = resources.local_lights[index];
            if(henka_scene_validate_light(&normalized.local_lights[index])!=HENKA_SUCCESS)
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        if (resources.reflection_probe_active[index])
        {
            normalized.reflection_probe_active[index] = true;
            normalized.reflection_probes[index] = resources.reflection_probes[index];
        }
    }
    document->storage->render_resources = normalized;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_get_render_resources(
    const henka_scene_document* document,
    henka_scene_render_resources* out_resources)
{
    if (out_resources != NULL)
    {
        memset(out_resources, 0, sizeof(*out_resources));
    }
    if (document == NULL || document->storage == NULL || out_resources == NULL ||
        henka_scene_render_resources_validate(&document->storage->render_resources) !=
            HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_resources = document->storage->render_resources;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_set_camera(
    henka_scene_document* document,
    const henka_camera* camera)
{
    if (document == NULL || document->storage == NULL || camera == NULL ||
        !henka_camera_is_valid(camera))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document->storage->camera = *camera;
    document->storage->has_camera = true;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_clear_camera(
    henka_scene_document* document)
{
    if (document == NULL || document->storage == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document->storage->has_camera = false;
    memset(&document->storage->camera, 0, sizeof(document->storage->camera));
    return HENKA_SUCCESS;
}

bool henka_scene_document_has_camera(
    const henka_scene_document* document)
{
    return document != NULL && document->storage != NULL && document->storage->has_camera;
}

henka_result henka_scene_document_get_camera(
    const henka_scene_document* document,
    henka_camera* out_camera)
{
    if (out_camera != NULL)
    {
        memset(out_camera, 0, sizeof(*out_camera));
    }
    if (document == NULL || document->storage == NULL || out_camera == NULL ||
        !document->storage->has_camera)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_camera = document->storage->camera;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_validate(const henka_scene_document* document)
{
    if (document == NULL || document->storage == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_scene_document_validate_storage(document->storage);
}

static uint32_t henka_scene_document_checksum(const uint8_t* data, size_t size)
{
    uint32_t checksum = UINT32_C(0xFFFFFFFF);
    size_t index;
    uint32_t bit;
    for (index = 0U; index < size; ++index)
    {
        checksum ^= data[index];
        for (bit = 0U; bit < 8U; ++bit)
        {
            checksum = (checksum & 1U) != 0U
                ? (checksum >> 1U) ^ UINT32_C(0xEDB88320)
                : checksum >> 1U;
        }
    }
    return ~checksum;
}

static void henka_scene_document_write_u16(uint8_t* destination, uint16_t value)
{
    destination[0] = (uint8_t)(value & 0xFFU);
    destination[1] = (uint8_t)((value >> 8U) & 0xFFU);
}

static void henka_scene_document_write_u32(uint8_t* destination, uint32_t value)
{
    destination[0] = (uint8_t)(value & 0xFFU);
    destination[1] = (uint8_t)((value >> 8U) & 0xFFU);
    destination[2] = (uint8_t)((value >> 16U) & 0xFFU);
    destination[3] = (uint8_t)((value >> 24U) & 0xFFU);
}

static void henka_scene_document_write_u64(uint8_t* destination, uint64_t value)
{
    uint32_t index;
    for (index = 0U; index < 8U; ++index)
    {
        destination[index] = (uint8_t)((value >> (index * 8U)) & 0xFFU);
    }
}

static uint16_t henka_scene_document_read_u16(const uint8_t* source)
{
    return (uint16_t)source[0] | (uint16_t)((uint16_t)source[1] << 8U);
}

static uint32_t henka_scene_document_read_u32(const uint8_t* source)
{
    return (uint32_t)source[0] |
        ((uint32_t)source[1] << 8U) |
        ((uint32_t)source[2] << 16U) |
        ((uint32_t)source[3] << 24U);
}

static uint64_t henka_scene_document_read_u64(const uint8_t* source)
{
    uint64_t value = 0U;
    uint32_t index;
    for (index = 0U; index < 8U; ++index)
    {
        value |= (uint64_t)source[index] << (index * 8U);
    }
    return value;
}

static bool henka_scene_document_payload_size(
    const henka_scene_document_storage* storage,
    size_t* out_size)
{
    size_t size = 0U;
    size_t index;
    const size_t inline_renderer_bytes =
        9U * sizeof(uint32_t) + 24U * sizeof(uint32_t) + sizeof(uint32_t);
    const size_t scene_name_length = storage == NULL
        ? 0U
        : henka_scene_document_bounded_length(
            storage->scene_name,
            sizeof(storage->scene_name));
    if (storage == NULL || out_size == NULL ||
        !henka_scene_document_scene_name_is_valid(storage->scene_name) ||
        scene_name_length > UINT16_MAX ||
        !henka_scene_document_size_add(&size, 2U + scene_name_length) ||
        !henka_scene_document_size_add(&size,
            (HENKA_SCENE_DOCUMENT_WEATHER_VALUE_COUNT + 1U) * sizeof(uint32_t)))
    {
        return false;
    }
    for (index = 0U; index < storage->object_count; ++index)
    {
        const henka_scene_document_object* object = &storage->objects[index];
        const size_t name_length = strlen(object->name);
        const size_t source_path_length = strlen(object->source.path);
        const size_t material_path_length = strlen(object->renderer.material_path);
        const size_t prompt_length = strlen(object->interaction.prompt);
        const size_t audio_path_length = strlen(object->audio.clip_path);
        const char* texture_paths[] = {
            object->renderer.base_color_texture_path,
            object->renderer.normal_texture_path,
            object->renderer.metallic_roughness_texture_path,
            object->renderer.occlusion_texture_path,
            object->renderer.emissive_texture_path,
            object->renderer.transmission_texture_path,
            object->renderer.thickness_texture_path};
        size_t texture_identity_bytes = sizeof(uint32_t);
        if (object->renderer.texture_descriptor_mask) texture_identity_bytes += sizeof(uint32_t);
        if (name_length > UINT16_MAX || source_path_length > UINT16_MAX ||
            material_path_length > UINT16_MAX || prompt_length > UINT16_MAX ||
            audio_path_length > UINT16_MAX)
        {
            return false;
        }
        for (size_t texture_index = 0U;
             texture_index < sizeof(texture_paths) / sizeof(texture_paths[0]);
             ++texture_index)
        {
            if (object->renderer.texture_descriptor_mask & (UINT32_C(1) << texture_index))
                texture_identity_bytes += 32U;
            const size_t texture_path_length = strlen(texture_paths[texture_index]);
            if (texture_path_length > UINT16_MAX ||
                !henka_scene_document_size_add(
                    &texture_identity_bytes,
                    2U + texture_path_length))
            {
                return false;
            }
        }
        if (!henka_scene_document_size_add(&size,
                8U + 8U + 4U + 2U + name_length + 40U +
                4U + 4U + 12U + 2U + source_path_length + 4U +
                3U * sizeof(uint64_t) +
                sizeof(uint32_t) + 10U * sizeof(uint32_t) +
                2U + material_path_length + 40U + inline_renderer_bytes +
                texture_identity_bytes +
                4U + 2U + prompt_length +
                4U + 4U + 12U + 4U + 8U + 12U + 4U + 20U + 4U + 4U +
                2U + audio_path_length + 4U + 16U + 4U + 40U))
        {
            return false;
        }
        if (object->interaction.proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID &&
            !henka_scene_document_size_add(&size,sizeof(uint64_t))) return false;
        if (object->hinged_door.enabled &&
            !henka_scene_document_size_add(&size,7U*sizeof(uint32_t))) return false;
        if (object->sprite2d.enabled)
        {
            const size_t path_length = strlen(object->sprite2d.atlas_path);
            if (path_length > UINT16_MAX ||
                !henka_scene_document_size_add(&size,
                    2U + path_length + HENKA_SCENE_DOCUMENT_SPRITE2D_VALUE_COUNT * sizeof(uint32_t)))
                return false;
        }
        if (object->tilemap2d.enabled)
        {
            const size_t layer_length=strlen(object->tilemap2d.layer_path);
            const size_t atlas_length=strlen(object->tilemap2d.atlas_path);
            if (layer_length>UINT16_MAX || atlas_length>UINT16_MAX ||
                !henka_scene_document_size_add(&size,4U+layer_length+atlas_length+
                    HENKA_SCENE_DOCUMENT_TILEMAP2D_VALUE_COUNT*sizeof(uint32_t))) return false;
            if (object->tilemap2d.tileset_path[0] && !henka_scene_document_size_add(&size,
                2U+strlen(object->tilemap2d.tileset_path))) return false;
        }
        if (object->player2d.enabled && !henka_scene_document_size_add(&size,
            HENKA_SCENE_DOCUMENT_PLAYER2D_FIXED_BYTES+2U+strlen(object->player2d.animation_path))) return false;
        if (object->player2d.enabled && object->player2d.camera_profile_enabled &&
            !henka_scene_document_size_add(&size,HENKA_SCENE_DOCUMENT_CAMERA_PROFILE2D_BYTES)) return false;
        if (object->parallax2d_enabled && !henka_scene_document_size_add(&size,
            (object->parallax2d_repeat_x || object->parallax2d_repeat_y)?12U:8U)) return false;
        if (object->light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE && !henka_scene_document_size_add(&size,
            object->light2d.kind==HENKA_DOCUMENT_LIGHT2D_AMBIENT?24U:
            object->light2d.kind==HENKA_DOCUMENT_LIGHT2D_POINT?36U:16U)) return false;
        if (object->particle2d_enabled && !henka_scene_document_size_add(&size,HENKA_SCENE_DOCUMENT_PARTICLE2D_BYTES)) return false;
        if (object->animation2d_enabled && !henka_scene_document_size_add(&size,14U+strlen(object->animation2d_path))) return false;
        if (object->player2d.enabled && object->player2d.physics_world_path[0] &&
            !henka_scene_document_size_add(&size,10U+strlen(object->player2d.physics_world_path))) return false;
        if (object->controller2d.enabled && !henka_scene_document_size_add(&size,52U)) return false;
        if (object->source.native_metadata_path[0] &&
            !henka_scene_document_size_add(&size,2U+strlen(object->source.native_metadata_path))) return false;
        for (size_t behavior_index = 0U;
             behavior_index < object->behavior_count;
             ++behavior_index)
        {
            const size_t path_length = strlen(object->behaviors[behavior_index].asset_path);
            if (path_length > UINT16_MAX ||
                !henka_scene_document_size_add(&size, 8U + 4U + 4U + 2U + path_length))
            {
                return false;
            }
        }
    }
    if (!henka_scene_document_size_add(&size, 9U * sizeof(uint32_t)))
    {
        return false;
    }
    if (!henka_scene_document_size_add(&size, sizeof(uint32_t)) ||
        (storage->has_camera &&
            !henka_scene_document_size_add(
                &size,
                HENKA_SCENE_DOCUMENT_CAMERA_VALUE_COUNT * sizeof(uint32_t))))
    {
        return false;
    }
    if (!henka_scene_document_size_add(
            &size,
            HENKA_SCENE_DOCUMENT_ENVIRONMENT_VALUE_COUNT * sizeof(uint32_t)))
    {
        return false;
    }
    if (!henka_scene_document_size_add(
            &size,
            HENKA_SCENE_DOCUMENT_RENDER_SETTINGS_VALUE_COUNT * sizeof(uint32_t)))
    {
        return false;
    }
    if (!henka_scene_document_size_add(
            &size,
            HENKA_SCENE_DOCUMENT_RENDER_RESOURCES_VALUE_COUNT * sizeof(uint32_t)))
    {
        return false;
    }
    const bool weather=henka_scene_document_writer_version(storage)>=HENKA_SCENE_DOCUMENT_PRECIPITATION_FORMAT_VERSION;
    if(storage->extended_lights.count || weather){
        const size_t record_bytes=(1U+HENKA_SCENE_DOCUMENT_LIGHT_VALUE_COUNT)*sizeof(uint32_t);
        if(storage->extended_lights.count>UINT32_MAX || storage->extended_lights.count>SIZE_MAX/record_bytes ||
            !henka_scene_document_size_add(&size,sizeof(uint32_t)) ||
            !henka_scene_document_size_add(&size,storage->extended_lights.count*record_bytes))return false;
    }
    if(weather && !henka_scene_document_size_add(&size,HENKA_SCENE_DOCUMENT_PRECIPITATION_WIRE_BYTES))return false;
    const size_t profiles=henka_scene_document_spot_cutoff_count(storage);
    if(henka_scene_document_writer_version(storage)>=HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_FORMAT_VERSION &&
        (profiles>UINT32_MAX || profiles>SIZE_MAX/HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_RECORD_BYTES ||
        !henka_scene_document_size_add(&size,sizeof(uint32_t)) ||
        !henka_scene_document_size_add(&size,profiles*HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_RECORD_BYTES)))return false;
    if(storage->weather_binding.relative_path[0] &&
        !henka_scene_document_size_add(&size,sizeof(uint16_t)+strlen(storage->weather_binding.relative_path)+sizeof(uint64_t)))return false;
    *out_size = size;
    return size <= HENKA_SCENE_DOCUMENT_MAX_FILE_BYTES - HENKA_SCENE_DOCUMENT_HEADER_BYTES;
}

static void henka_scene_document_writer_bytes(
    henka_scene_document_writer* writer,
    const void* data,
    size_t size)
{
    if (writer == NULL || writer->failed || data == NULL ||
        size > writer->capacity - writer->position)
    {
        if (writer != NULL)
        {
            writer->failed = true;
        }
        return;
    }
    memcpy(writer->data + writer->position, data, size);
    writer->position += size;
}

static void henka_scene_document_writer_u16(henka_scene_document_writer* writer, uint16_t value)
{
    uint8_t bytes[2];
    henka_scene_document_write_u16(bytes, value);
    henka_scene_document_writer_bytes(writer, bytes, sizeof(bytes));
}

static void henka_scene_document_writer_u32(henka_scene_document_writer* writer, uint32_t value)
{
    uint8_t bytes[4];
    henka_scene_document_write_u32(bytes, value);
    henka_scene_document_writer_bytes(writer, bytes, sizeof(bytes));
}

static void henka_scene_document_writer_u64(henka_scene_document_writer* writer, uint64_t value)
{
    uint8_t bytes[8];
    henka_scene_document_write_u64(bytes, value);
    henka_scene_document_writer_bytes(writer, bytes, sizeof(bytes));
}

static void henka_scene_document_writer_float(henka_scene_document_writer* writer, float value)
{
    uint32_t bits = 0U;
    _Static_assert(sizeof(float) == sizeof(uint32_t), "Scene Document requires 32-bit float");
    memcpy(&bits, &value, sizeof(bits));
    henka_scene_document_writer_u32(writer, bits);
}

static void henka_scene_document_writer_string(
    henka_scene_document_writer* writer,
    const char* value)
{
    const size_t length = strlen(value);
    henka_scene_document_writer_u16(writer, (uint16_t)length);
    henka_scene_document_writer_bytes(writer, value, length);
}

static void henka_scene_document_encode_particle2d(henka_scene_document_writer* w,const henka_scene_document_object* o)
{
    const henka_particle2d_config* p=&o->particle2d;
    henka_scene_document_writer_u64(w,p->seed);
    henka_scene_document_writer_u32(w,p->delay_ticks);
    henka_scene_document_writer_u32(w,p->interval_ticks);
    henka_scene_document_writer_u32(w,p->burst_count);
    henka_scene_document_writer_u32(w,p->lifetime_ticks);
    henka_scene_document_writer_u32(w,p->duration_ticks);
    henka_scene_document_writer_float(w,p->velocity_min.x);
    henka_scene_document_writer_float(w,p->velocity_min.y);
    henka_scene_document_writer_float(w,p->velocity_max.x);
    henka_scene_document_writer_float(w,p->velocity_max.y);
    henka_scene_document_writer_float(w,p->acceleration.x);
    henka_scene_document_writer_float(w,p->acceleration.y);
    henka_scene_document_writer_float(w,p->start_scale);
    henka_scene_document_writer_float(w,p->end_scale);
    henka_scene_document_writer_float(w,p->end_alpha);
    henka_scene_document_writer_float(w,p->spin_min);
    henka_scene_document_writer_float(w,p->spin_max);
    henka_scene_document_writer_u32(w,p->additive?1U:0U);
    henka_scene_document_writer_u32(w,(uint32_t)o->particle2d_activation);
    henka_scene_document_writer_u64(w,o->particle2d_event_id);
}

static void henka_scene_document_encode_light2d(henka_scene_document_writer* w,const henka_scene_document_light2d* l)
{
    henka_scene_document_writer_u32(w,(uint32_t)l->kind);
    if (l->kind==HENKA_DOCUMENT_LIGHT2D_OCCLUDER)
    {
        henka_scene_document_writer_float(w,l->half.x);
        henka_scene_document_writer_float(w,l->half.y);
        henka_scene_document_writer_u32(w,l->mask);
        return;
    }
    henka_scene_document_writer_float(w,l->color.x);
    henka_scene_document_writer_float(w,l->color.y);
    henka_scene_document_writer_float(w,l->color.z);
    henka_scene_document_writer_u32(w,(uint32_t)((int64_t)l->minimum_layer+INT64_C(2147483648)));
    henka_scene_document_writer_u32(w,(uint32_t)((int64_t)l->maximum_layer+INT64_C(2147483648)));
    if (l->kind==HENKA_DOCUMENT_LIGHT2D_POINT)
    {
        henka_scene_document_writer_float(w,l->radius);
        henka_scene_document_writer_float(w,l->intensity);
        henka_scene_document_writer_u32(w,l->mask);
    }
}

static void henka_scene_document_encode_camera_profile2d(henka_scene_document_writer* w,
    const henka_camera2d_profile* p)
{
    henka_scene_document_writer_u32(w,(p->bounded?1U:0U)|(p->pixel_aligned?2U:0U));
    henka_scene_document_writer_float(w,p->follow.dead_zone.x);
    henka_scene_document_writer_float(w,p->follow.dead_zone.y);
    henka_scene_document_writer_float(w,p->follow.look_ahead_seconds);
    henka_scene_document_writer_float(w,p->follow.responsiveness);
    henka_scene_document_writer_float(w,p->bounded?p->bounds.minimum.x:0);
    henka_scene_document_writer_float(w,p->bounded?p->bounds.minimum.y:0);
    henka_scene_document_writer_float(w,p->bounded?p->bounds.maximum.x:0);
    henka_scene_document_writer_float(w,p->bounded?p->bounds.maximum.y:0);
    henka_scene_document_writer_float(w,p->pixel_aligned?p->pixels_per_unit:0);
    henka_scene_document_writer_u32(w,p->pixel_aligned?p->integer_zoom:0);
}
static void henka_scene_document_encode_player2d(henka_scene_document_writer* w,
    const henka_scene_document_player2d* p)
{
    const henka_controller2d_config* c=&p->controller;
    henka_scene_document_writer_u32(w,(uint32_t)c->mode);
    henka_scene_document_writer_float(w,c->half.x);
    henka_scene_document_writer_float(w,c->half.y);
    henka_scene_document_writer_float(w,c->speed);
    henka_scene_document_writer_float(w,c->acceleration);
    henka_scene_document_writer_float(w,c->gravity);
    henka_scene_document_writer_float(w,c->jump_speed);
    henka_scene_document_writer_float(w,c->terminal_speed);
    henka_scene_document_writer_u32(w,c->mask);
    henka_scene_document_writer_u32(w,c->coyote_ticks);
    henka_scene_document_writer_u32(w,c->buffer_ticks);
    henka_scene_document_writer_u32(w,p->follow_camera?1U:0U);
    henka_scene_document_writer_u64(w,p->initial_state);
    henka_scene_document_writer_string(w,p->animation_path);
}

static void henka_scene_document_encode_descriptor(henka_scene_document_writer* writer,
    const henka_texture_descriptor* d, uint32_t flags);
static void henka_scene_document_encode_sprite2d(henka_scene_document_writer* writer,
    const henka_scene_document_sprite2d* s);

static void henka_scene_document_encode_tilemap2d(henka_scene_document_writer* writer,
    const henka_scene_document_tilemap2d* t);

static void henka_scene_document_encode_object(
    henka_scene_document_writer* writer,
    const henka_scene_document_object* object)
{
    uint32_t flags = 0U;
    if (object->visible) flags |= HENKA_SCENE_DOCUMENT_FLAG_VISIBLE;
    if (object->renderer.enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_RENDERER_ENABLED;
    if (object->renderer.material_override) flags |= HENKA_SCENE_DOCUMENT_FLAG_MATERIAL_OVERRIDE;
    if (object->interaction.enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_INTERACTION_ENABLED;
    if (object->interaction.proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID) flags |= HENKA_SCENE_DOCUMENT_FLAG_INTERACTION_PROXY;
    if (object->renderer.texture_descriptor_mask) flags |= HENKA_SCENE_DOCUMENT_FLAG_DESCRIPTORS;
    if (object->hinged_door.enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_HINGED_DOOR;
    if (object->physics.enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_PHYSICS_ENABLED;
    if (object->physics.is_trigger) flags |= HENKA_SCENE_DOCUMENT_FLAG_TRIGGER;
    if (object->audio.enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_AUDIO_ENABLED;
    if (object->audio.looping) flags |= HENKA_SCENE_DOCUMENT_FLAG_AUDIO_LOOPING;
    if (object->audio.spatial) flags |= HENKA_SCENE_DOCUMENT_FLAG_AUDIO_SPATIAL;
    if (object->audio.streaming) flags |= HENKA_SCENE_DOCUMENT_FLAG_AUDIO_STREAMING;
    if (object->character_controller.enabled)
        flags |= HENKA_SCENE_DOCUMENT_FLAG_CHARACTER_CONTROLLER_ENABLED;
    if (object->sprite2d.enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_SPRITE2D;
    if (object->player2d.enabled)
    {
        flags |= HENKA_SCENE_DOCUMENT_FLAG_PLAYER2D;
        if (object->player2d.camera_profile_enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_CAMERA_PROFILE2D;
    }
    if (object->light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE) flags |= HENKA_SCENE_DOCUMENT_FLAG_LIGHT2D;
    if (object->particle2d_enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_PARTICLE2D;
    if (object->animation2d_enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_PASSIVE_ANIMATION2D;
    if (object->player2d.enabled && object->player2d.physics_world_path[0]) flags |= HENKA_SCENE_DOCUMENT_FLAG_PHYSICS2D_WORLD;
    if (object->controller2d.enabled) flags |= HENKA_SCENE_DOCUMENT_FLAG_CONTROLLER2D;
    if (object->source.native_metadata_path[0]) flags |= HENKA_SCENE_DOCUMENT_FLAG_NATIVE_METADATA;
    if (object->parallax2d_enabled)
    {
        flags |= HENKA_SCENE_DOCUMENT_FLAG_PARALLAX2D;
        if (object->parallax2d_repeat_x || object->parallax2d_repeat_y) flags |= HENKA_SCENE_DOCUMENT_FLAG_REPEAT2D;
    }
    if (object->tilemap2d.enabled)
    {
        flags |= HENKA_SCENE_DOCUMENT_FLAG_TILEMAP2D;
        if (object->tilemap2d.tileset_path[0]) flags |= HENKA_SCENE_DOCUMENT_FLAG_TILESET2D;
    }

    henka_scene_document_writer_u64(writer, object->id);
    henka_scene_document_writer_u64(writer, object->parent_id);
    henka_scene_document_writer_u32(writer, flags);
    henka_scene_document_writer_string(writer, object->name);
    henka_scene_document_writer_float(writer, object->transform.position.x);
    henka_scene_document_writer_float(writer, object->transform.position.y);
    henka_scene_document_writer_float(writer, object->transform.position.z);
    henka_scene_document_writer_float(writer, object->transform.rotation.x);
    henka_scene_document_writer_float(writer, object->transform.rotation.y);
    henka_scene_document_writer_float(writer, object->transform.rotation.z);
    henka_scene_document_writer_float(writer, object->transform.rotation.w);
    henka_scene_document_writer_float(writer, object->transform.scale.x);
    henka_scene_document_writer_float(writer, object->transform.scale.y);
    henka_scene_document_writer_float(writer, object->transform.scale.z);
    henka_scene_document_writer_u32(writer, (uint32_t)object->source.kind);
    henka_scene_document_writer_u32(writer, (uint32_t)object->source.primitive);
    henka_scene_document_writer_float(writer, object->source.primitive_dimensions.x);
    henka_scene_document_writer_float(writer, object->source.primitive_dimensions.y);
    henka_scene_document_writer_float(writer, object->source.primitive_dimensions.z);
    henka_scene_document_writer_string(writer, object->source.path);
    henka_scene_document_writer_u32(writer, (uint32_t)object->source.asset_kind);
    henka_scene_document_writer_u64(
        writer, object->source.prefab_instance_root_id);
    henka_scene_document_writer_u64(writer, object->source.prefab_source_id);
    henka_scene_document_writer_u64(
        writer, object->source.prefab_source_revision);
    {
        const henka_transform prefab_local_transform =
            object->source.prefab_local_transform_override
                ? object->source.prefab_local_transform
                : henka_transform_identity();
        henka_scene_document_writer_u32(
            writer,
            object->source.prefab_local_transform_override ? 1U : 0U);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.position.x);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.position.y);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.position.z);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.rotation.x);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.rotation.y);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.rotation.z);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.rotation.w);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.scale.x);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.scale.y);
        henka_scene_document_writer_float(
            writer, prefab_local_transform.scale.z);
    }
    henka_scene_document_writer_string(writer, object->renderer.material_path);
    henka_scene_document_writer_float(writer, object->renderer.base_color.x);
    henka_scene_document_writer_float(writer, object->renderer.base_color.y);
    henka_scene_document_writer_float(writer, object->renderer.base_color.z);
    henka_scene_document_writer_float(writer, object->renderer.base_color.w);
    henka_scene_document_writer_float(writer, object->renderer.metallic);
    henka_scene_document_writer_float(writer, object->renderer.roughness);
    henka_scene_document_writer_float(writer, object->renderer.emissive.x);
    henka_scene_document_writer_float(writer, object->renderer.emissive.y);
    henka_scene_document_writer_float(writer, object->renderer.emissive.z);
    henka_scene_document_writer_float(writer, object->renderer.emissive_strength);
    henka_scene_document_writer_u32(writer, (uint32_t)object->renderer.material_type);
    henka_scene_document_writer_u32(writer, (uint32_t)object->renderer.alpha_mode);
    henka_scene_document_writer_u32(writer, (uint32_t)object->renderer.base_color_uv_set);
    henka_scene_document_writer_u32(writer, (uint32_t)object->renderer.normal_uv_set);
    henka_scene_document_writer_u32(
        writer, (uint32_t)object->renderer.metallic_roughness_uv_set);
    henka_scene_document_writer_u32(writer, (uint32_t)object->renderer.occlusion_uv_set);
    henka_scene_document_writer_u32(writer, (uint32_t)object->renderer.emissive_uv_set);
    henka_scene_document_writer_u32(
        writer, (uint32_t)object->renderer.transmission_uv_set);
    henka_scene_document_writer_u32(writer, (uint32_t)object->renderer.thickness_uv_set);
    henka_scene_document_writer_float(writer, object->renderer.specular_factor);
    henka_scene_document_writer_float(writer, object->renderer.specular_color.x);
    henka_scene_document_writer_float(writer, object->renderer.specular_color.y);
    henka_scene_document_writer_float(writer, object->renderer.specular_color.z);
    henka_scene_document_writer_float(writer, object->renderer.ior);
    henka_scene_document_writer_float(writer, object->renderer.transmission);
    henka_scene_document_writer_float(writer, object->renderer.thickness);
    henka_scene_document_writer_float(writer, object->renderer.attenuation_distance);
    henka_scene_document_writer_float(writer, object->renderer.attenuation_color.x);
    henka_scene_document_writer_float(writer, object->renderer.attenuation_color.y);
    henka_scene_document_writer_float(writer, object->renderer.attenuation_color.z);
    henka_scene_document_writer_float(writer, object->renderer.subsurface);
    henka_scene_document_writer_float(writer, object->renderer.subsurface_color.x);
    henka_scene_document_writer_float(writer, object->renderer.subsurface_color.y);
    henka_scene_document_writer_float(writer, object->renderer.subsurface_color.z);
    henka_scene_document_writer_float(writer, object->renderer.normal_scale);
    henka_scene_document_writer_float(writer, object->renderer.occlusion_strength);
    henka_scene_document_writer_float(writer, object->renderer.clearcoat);
    henka_scene_document_writer_float(writer, object->renderer.clearcoat_roughness);
    henka_scene_document_writer_float(writer, object->renderer.alpha_cutoff);
    henka_scene_document_writer_float(writer, object->renderer.sheen_color.x);
    henka_scene_document_writer_float(writer, object->renderer.sheen_color.y);
    henka_scene_document_writer_float(writer, object->renderer.sheen_color.z);
    henka_scene_document_writer_float(writer, object->renderer.sheen_roughness);
    {
        uint32_t material_flags = 0U;
        if (object->renderer.use_lighting) material_flags |= UINT32_C(1) << 0U;
        if (object->renderer.depth_test) material_flags |= UINT32_C(1) << 1U;
        if (object->renderer.double_sided) material_flags |= UINT32_C(1) << 2U;
        if (object->renderer.cast_shadows) material_flags |= UINT32_C(1) << 3U;
        if (object->renderer.receive_shadows) material_flags |= UINT32_C(1) << 4U;
        if (object->renderer.use_texture) material_flags |= UINT32_C(1) << 5U;
        henka_scene_document_writer_u32(writer, material_flags);
    }
    henka_scene_document_writer_u32(
        writer,
        object->renderer.texture_override_mask);
    henka_scene_document_writer_string(
        writer,
        object->renderer.base_color_texture_path);
    henka_scene_document_writer_string(
        writer,
        object->renderer.normal_texture_path);
    henka_scene_document_writer_string(
        writer,
        object->renderer.metallic_roughness_texture_path);
    henka_scene_document_writer_string(
        writer,
        object->renderer.occlusion_texture_path);
    henka_scene_document_writer_string(
        writer,
        object->renderer.emissive_texture_path);
    henka_scene_document_writer_string(
        writer,
        object->renderer.transmission_texture_path);
    henka_scene_document_writer_string(
        writer,
        object->renderer.thickness_texture_path);
    if (object->renderer.texture_descriptor_mask)
    {
        henka_scene_document_writer_u32(writer, object->renderer.texture_descriptor_mask);
        for (size_t i = 0U; i < 7U; ++i)
        {
            if (!(object->renderer.texture_descriptor_mask & (UINT32_C(1) << i))) continue;
            const henka_texture_descriptor* d = &object->renderer.texture_descriptors[i];
            henka_scene_document_encode_descriptor(writer, d,
                (d->generate_mipmaps ? 1U : 0U) | (d->vertical_flip ? 2U : 0U));
        }
    }
    henka_scene_document_writer_float(writer, object->interaction.max_distance);
    henka_scene_document_writer_string(writer, object->interaction.prompt);
    if(object->interaction.proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
        henka_scene_document_writer_u64(writer,object->interaction.proxy_parent_id);
    if(object->hinged_door.enabled)
    {
        const henka_scene_document_hinged_door* door=&object->hinged_door;
        henka_scene_document_writer_float(writer,door->hinge_local.x);
        henka_scene_document_writer_float(writer,door->hinge_local.y);
        henka_scene_document_writer_float(writer,door->hinge_local.z);
        henka_scene_document_writer_float(writer,door->rotation_local.x);
        henka_scene_document_writer_float(writer,door->rotation_local.y);
        henka_scene_document_writer_float(writer,door->rotation_local.z);
        henka_scene_document_writer_u32(writer,door->duration_ticks);
    }
    henka_scene_document_writer_u32(writer, (uint32_t)object->physics.body_type);
    henka_scene_document_writer_u32(writer, (uint32_t)object->physics.shape);
    henka_scene_document_writer_float(writer, object->physics.collider_offset.x);
    henka_scene_document_writer_float(writer, object->physics.collider_offset.y);
    henka_scene_document_writer_float(writer, object->physics.collider_offset.z);
    henka_scene_document_writer_float(writer, object->physics.sphere_radius);
    henka_scene_document_writer_float(writer, object->physics.capsule_radius);
    henka_scene_document_writer_float(writer, object->physics.capsule_half_height);
    henka_scene_document_writer_float(writer, object->physics.box_half_extents.x);
    henka_scene_document_writer_float(writer, object->physics.box_half_extents.y);
    henka_scene_document_writer_float(writer, object->physics.box_half_extents.z);
    henka_scene_document_writer_float(writer, object->physics.mass);
    henka_scene_document_writer_float(writer, object->physics.material.restitution);
    henka_scene_document_writer_float(writer, object->physics.material.static_friction);
    henka_scene_document_writer_float(writer, object->physics.material.dynamic_friction);
    henka_scene_document_writer_float(writer, object->physics.material.linear_damping);
    henka_scene_document_writer_float(writer, object->physics.material.angular_damping);
    henka_scene_document_writer_u32(writer, object->physics.layer);
    henka_scene_document_writer_u32(writer, object->physics.mask);
    henka_scene_document_writer_string(writer, object->audio.clip_path);
    henka_scene_document_writer_u32(writer, (uint32_t)object->audio.bus);
    henka_scene_document_writer_float(writer, object->audio.gain);
    henka_scene_document_writer_float(writer, object->audio.pitch);
    henka_scene_document_writer_float(writer, object->audio.min_distance);
    henka_scene_document_writer_float(writer, object->audio.max_distance);
    henka_scene_document_writer_u32(writer, (uint32_t)object->behavior_count);
    for (size_t behavior_index = 0U;
         behavior_index < object->behavior_count;
         ++behavior_index)
    {
        const henka_scene_document_behavior* behavior = &object->behaviors[behavior_index];
        henka_scene_document_writer_u32(
            writer,
            behavior->enabled ? HENKA_SCENE_DOCUMENT_BEHAVIOR_FLAG_ENABLED : 0U);
        henka_scene_document_writer_u64(writer, behavior->id);
        henka_scene_document_writer_u32(writer, (uint32_t)behavior->language);
        henka_scene_document_writer_string(writer, behavior->asset_path);
    }
    henka_scene_document_writer_float(writer, object->character_controller.radius);
    henka_scene_document_writer_float(writer, object->character_controller.half_height);
    henka_scene_document_writer_float(writer, object->character_controller.max_speed);
    henka_scene_document_writer_float(writer, object->character_controller.jump_speed);
    henka_scene_document_writer_float(writer, object->character_controller.acceleration);
    henka_scene_document_writer_float(writer, object->character_controller.deceleration);
    henka_scene_document_writer_float(writer, object->character_controller.air_control);
    henka_scene_document_writer_float(writer, object->character_controller.slope_limit_degrees);
    henka_scene_document_writer_u32(writer, object->character_controller.layer);
    henka_scene_document_writer_u32(writer, object->character_controller.mask);
    if (object->sprite2d.enabled) henka_scene_document_encode_sprite2d(writer, &object->sprite2d);
    if (object->tilemap2d.enabled) henka_scene_document_encode_tilemap2d(writer,&object->tilemap2d);
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_TILESET2D)!=0U)
        henka_scene_document_writer_string(writer,object->tilemap2d.tileset_path);
    if (object->player2d.enabled) henka_scene_document_encode_player2d(writer,&object->player2d);
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_CAMERA_PROFILE2D)!=0U)
        henka_scene_document_encode_camera_profile2d(writer,&object->player2d.camera_profile);
    if (object->parallax2d_enabled)
    {
        henka_scene_document_writer_float(writer,object->parallax2d_factor.x);
        henka_scene_document_writer_float(writer,object->parallax2d_factor.y);
        if ((flags & HENKA_SCENE_DOCUMENT_FLAG_REPEAT2D)!=0U)
            henka_scene_document_writer_u32(writer,(object->parallax2d_repeat_x?1U:0U)|(object->parallax2d_repeat_y?2U:0U));
    }
    if (object->light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE) henka_scene_document_encode_light2d(writer,&object->light2d);
    if (object->particle2d_enabled) henka_scene_document_encode_particle2d(writer,object);
    if (object->animation2d_enabled)
    {
        henka_scene_document_writer_string(writer,object->animation2d_path);
        henka_scene_document_writer_u64(writer,object->animation2d_initial_state);
        henka_scene_document_writer_u32(writer,object->animation2d_flags);
    }
    if (flags & HENKA_SCENE_DOCUMENT_FLAG_PHYSICS2D_WORLD)
    {
        henka_scene_document_writer_string(writer,object->player2d.physics_world_path);
        henka_scene_document_writer_u32(writer,object->player2d.collision_layer);
        henka_scene_document_writer_float(writer,object->player2d.collision_friction);
    }
    if (flags & HENKA_SCENE_DOCUMENT_FLAG_CONTROLLER2D)
    {
        const henka_controller2d_config* c=&object->controller2d.config;
        henka_scene_document_writer_u32(writer,(uint32_t)c->mode);
        henka_scene_document_writer_float(writer,c->half.x);
        henka_scene_document_writer_float(writer,c->half.y);
        henka_scene_document_writer_float(writer,c->speed);
        henka_scene_document_writer_float(writer,c->acceleration);
        henka_scene_document_writer_float(writer,c->gravity);
        henka_scene_document_writer_float(writer,c->jump_speed);
        henka_scene_document_writer_float(writer,c->terminal_speed);
        henka_scene_document_writer_u32(writer,c->mask);
        henka_scene_document_writer_u32(writer,c->coyote_ticks);
        henka_scene_document_writer_u32(writer,c->buffer_ticks);
        henka_scene_document_writer_u32(writer,object->controller2d.collision_layer);
        henka_scene_document_writer_float(writer,object->controller2d.collision_friction);
    }
    if (flags&HENKA_SCENE_DOCUMENT_FLAG_NATIVE_METADATA)
        henka_scene_document_writer_string(writer,object->source.native_metadata_path);
}

static void henka_scene_document_encode_environment(
    henka_scene_document_writer* writer,
    const henka_scene_document_environment_value* environment)
{
    uint32_t sun_flags = 0U;
    uint32_t moon_flags = 0U;

    henka_scene_document_writer_float(writer, environment->ground_color.x);
    henka_scene_document_writer_float(writer, environment->ground_color.y);
    henka_scene_document_writer_float(writer, environment->ground_color.z);
    henka_scene_document_writer_float(writer, environment->horizon_color.x);
    henka_scene_document_writer_float(writer, environment->horizon_color.y);
    henka_scene_document_writer_float(writer, environment->horizon_color.z);
    henka_scene_document_writer_float(writer, environment->zenith_color.x);
    henka_scene_document_writer_float(writer, environment->zenith_color.y);
    henka_scene_document_writer_float(writer, environment->zenith_color.z);
    henka_scene_document_writer_float(writer, environment->intensity);
    henka_scene_document_writer_float(writer, environment->hdr_rotation);
    henka_scene_document_writer_u32(writer, (uint32_t)environment->mode);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.rayleigh_scattering);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.mie_scattering);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.mie_anisotropy);
    henka_scene_document_writer_float(writer, environment->atmosphere.density);
    henka_scene_document_writer_float(writer, environment->atmosphere.turbidity);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.ozone_absorption);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.atmosphere_height);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.planet_radius);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.ground_albedo.x);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.ground_albedo.y);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.ground_albedo.z);
    henka_scene_document_writer_float(
        writer, environment->atmosphere.horizon_intensity);
    if (environment->sun.enabled) sun_flags |= HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED;
    if (environment->sun.manual_direction)
        sun_flags |= HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_MANUAL_DIRECTION;
    henka_scene_document_writer_u32(writer, sun_flags);
    henka_scene_document_writer_float(writer, environment->sun.direction.x);
    henka_scene_document_writer_float(writer, environment->sun.direction.y);
    henka_scene_document_writer_float(writer, environment->sun.direction.z);
    henka_scene_document_writer_float(writer, environment->sun.color.x);
    henka_scene_document_writer_float(writer, environment->sun.color.y);
    henka_scene_document_writer_float(writer, environment->sun.color.z);
    henka_scene_document_writer_float(writer, environment->sun.intensity);
    henka_scene_document_writer_float(writer, environment->sun.angular_radius);
    if (environment->moon.enabled) moon_flags |= HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED;
    if (environment->moon.manual_direction)
        moon_flags |= HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_MANUAL_DIRECTION;
    henka_scene_document_writer_u32(writer, moon_flags);
    henka_scene_document_writer_float(writer, environment->moon.direction.x);
    henka_scene_document_writer_float(writer, environment->moon.direction.y);
    henka_scene_document_writer_float(writer, environment->moon.direction.z);
    henka_scene_document_writer_float(writer, environment->moon.color.x);
    henka_scene_document_writer_float(writer, environment->moon.color.y);
    henka_scene_document_writer_float(writer, environment->moon.color.z);
    henka_scene_document_writer_float(writer, environment->moon.intensity);
    henka_scene_document_writer_float(writer, environment->moon.angular_radius);
    henka_scene_document_writer_u32(
        writer,
        environment->stars.enabled ? HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED : 0U);
    henka_scene_document_writer_float(writer, environment->stars.intensity);
    henka_scene_document_writer_float(writer, environment->stars.rotation);
    henka_scene_document_writer_float(writer, environment->time_of_day_hours);
    henka_scene_document_writer_float(writer, environment->day_length_seconds);
    henka_scene_document_writer_float(writer, environment->time_scale);
    henka_scene_document_writer_u32(
        writer,
        environment->time_of_day_enabled
            ? HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED
            : 0U);
}

static void henka_scene_document_encode_weather(
    henka_scene_document_writer* writer,
    const henka_scene_document_environment_value* environment)
{
    henka_scene_document_writer_u32(writer, environment->clouds.enabled ? 1U : 0U);
    henka_scene_document_writer_float(writer, environment->clouds.coverage);
    henka_scene_document_writer_float(writer, environment->clouds.density);
    henka_scene_document_writer_float(writer, environment->clouds.base_height);
    henka_scene_document_writer_float(writer, environment->clouds.thickness);
    henka_scene_document_writer_float(writer, environment->clouds.horizontal_scale);
    henka_scene_document_writer_float(writer, environment->clouds.wind.x);
    henka_scene_document_writer_float(writer, environment->clouds.wind.y);
    henka_scene_document_writer_float(writer, environment->clouds.offset.x);
    henka_scene_document_writer_float(writer, environment->clouds.offset.y);
    henka_scene_document_writer_float(writer, environment->clouds.shadow_strength);
    henka_scene_document_writer_float(writer, environment->aerial_perspective_density);
}

static void henka_scene_document_encode_render_settings(
    henka_scene_document_writer* writer,
    const henka_scene_render_settings* settings)
{
    henka_scene_document_writer_float(writer, settings->light_direction.x);
    henka_scene_document_writer_float(writer, settings->light_direction.y);
    henka_scene_document_writer_float(writer, settings->light_direction.z);
    henka_scene_document_writer_float(writer, settings->light_color.x);
    henka_scene_document_writer_float(writer, settings->light_color.y);
    henka_scene_document_writer_float(writer, settings->light_color.z);
    henka_scene_document_writer_float(writer, settings->light_intensity);
    henka_scene_document_writer_float(writer, settings->ambient_color.x);
    henka_scene_document_writer_float(writer, settings->ambient_color.y);
    henka_scene_document_writer_float(writer, settings->ambient_color.z);
    henka_scene_document_writer_u32(writer, settings->fog.enabled ? 1U : 0U);
    henka_scene_document_writer_u32(writer, (uint32_t)settings->fog.mode);
    henka_scene_document_writer_float(writer, settings->fog.color.x);
    henka_scene_document_writer_float(writer, settings->fog.color.y);
    henka_scene_document_writer_float(writer, settings->fog.color.z);
    henka_scene_document_writer_float(writer, settings->fog.start_distance);
    henka_scene_document_writer_float(writer, settings->fog.end_distance);
    henka_scene_document_writer_float(writer, settings->fog.density);
}

static void henka_scene_document_encode_light(henka_scene_document_writer* writer,
    const henka_scene_light_desc* light,bool active)
{
        henka_scene_document_writer_u32(
            writer, active ? 1U : 0U);
        henka_scene_document_writer_u32(writer, (uint32_t)light->type);
        henka_scene_document_writer_float(writer, light->position.x);
        henka_scene_document_writer_float(writer, light->position.y);
        henka_scene_document_writer_float(writer, light->position.z);
        henka_scene_document_writer_float(writer, light->direction.x);
        henka_scene_document_writer_float(writer, light->direction.y);
        henka_scene_document_writer_float(writer, light->direction.z);
        henka_scene_document_writer_float(writer, light->color.x);
        henka_scene_document_writer_float(writer, light->color.y);
        henka_scene_document_writer_float(writer, light->color.z);
        henka_scene_document_writer_float(writer, light->intensity);
        henka_scene_document_writer_float(writer, light->range);
        henka_scene_document_writer_float(writer, light->inner_cone_cosine);
        henka_scene_document_writer_float(writer, light->outer_cone_cosine);
        henka_scene_document_writer_u32(writer, light->enabled ? 1U : 0U);
}

static void henka_scene_document_encode_spot_cutoff(
    henka_scene_document_writer* writer,uint32_t id,const henka_scene_spot_cutoff* c)
{
    henka_scene_document_writer_u32(writer,id);
    henka_scene_document_writer_float(writer,c->up.x);
    henka_scene_document_writer_float(writer,c->up.y);
    henka_scene_document_writer_float(writer,c->up.z);
    henka_scene_document_writer_float(writer,c->fade_start_radians);
    henka_scene_document_writer_float(writer,c->fade_end_radians);
}

static void henka_scene_document_encode_render_resources(
    henka_scene_document_writer* writer,const henka_scene_render_resources* resources)
{
    uint32_t index;
    for(index=0U;index<HENKA_SCENE_MAX_LOCAL_LIGHTS;++index)
        henka_scene_document_encode_light(writer,&resources->local_lights[index],resources->local_light_active[index]);
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        const henka_scene_reflection_probe_desc* probe =
            &resources->reflection_probes[index];
        henka_scene_document_writer_u32(
            writer, resources->reflection_probe_active[index] ? 1U : 0U);
        henka_scene_document_writer_float(writer, probe->position.x);
        henka_scene_document_writer_float(writer, probe->position.y);
        henka_scene_document_writer_float(writer, probe->position.z);
        henka_scene_document_writer_float(writer, probe->extents.x);
        henka_scene_document_writer_float(writer, probe->extents.y);
        henka_scene_document_writer_float(writer, probe->extents.z);
        henka_scene_document_writer_float(writer, probe->influence);
        henka_scene_document_writer_u32(writer, probe->enabled ? 1U : 0U);
        henka_scene_document_writer_u32(writer, probe->box_projection ? 1U : 0U);
    }
}

static bool henka_scene_document_reader_bytes(
    henka_scene_document_reader* reader,
    void* destination,
    size_t size)
{
    if (reader == NULL || reader->failed || destination == NULL ||
        size > reader->size - reader->position)
    {
        if (reader != NULL)
        {
            reader->failed = true;
        }
        return false;
    }
    memcpy(destination, reader->data + reader->position, size);
    reader->position += size;
    return true;
}

static bool henka_scene_document_reader_u16(henka_scene_document_reader* reader, uint16_t* out_value)
{
    uint8_t bytes[2];
    if (out_value == NULL || !henka_scene_document_reader_bytes(reader, bytes, sizeof(bytes))) return false;
    *out_value = henka_scene_document_read_u16(bytes);
    return true;
}

static bool henka_scene_document_reader_u32(henka_scene_document_reader* reader, uint32_t* out_value)
{
    uint8_t bytes[4];
    if (out_value == NULL || !henka_scene_document_reader_bytes(reader, bytes, sizeof(bytes))) return false;
    *out_value = henka_scene_document_read_u32(bytes);
    return true;
}

static bool henka_scene_document_reader_u64(henka_scene_document_reader* reader, uint64_t* out_value)
{
    uint8_t bytes[8];
    if (out_value == NULL || !henka_scene_document_reader_bytes(reader, bytes, sizeof(bytes))) return false;
    *out_value = henka_scene_document_read_u64(bytes);
    return true;
}

static bool henka_scene_document_reader_float(henka_scene_document_reader* reader, float* out_value)
{
    uint32_t bits;
    if (out_value == NULL || !henka_scene_document_reader_u32(reader, &bits)) return false;
    memcpy(out_value, &bits, sizeof(bits));
    return true;
}

static bool henka_scene_document_reader_string(
    henka_scene_document_reader* reader,
    char* destination,
    size_t capacity)
{
    uint16_t length;
    if (destination == NULL || capacity == 0U ||
        !henka_scene_document_reader_u16(reader, &length) ||
        (size_t)length >= capacity ||
        !henka_scene_document_reader_bytes(reader, destination, length))
    {
        if (reader != NULL) reader->failed = true;
        return false;
    }
    destination[length] = '\0';
    return true;
}

#include "scene_document_sprite2d_codec.inc"
#include "scene_document_tilemap2d_codec.inc"

static bool henka_scene_document_decode_particle2d(henka_scene_document_reader* r,henka_scene_document_object* out)
{
    henka_particle2d_config p={0};
    uint32_t blend,activation;
    uint64_t event_id;
    if (!henka_scene_document_reader_u64(r,&p.seed) ||
        !henka_scene_document_reader_u32(r,&p.delay_ticks) ||
        !henka_scene_document_reader_u32(r,&p.interval_ticks) ||
        !henka_scene_document_reader_u32(r,&p.burst_count) ||
        !henka_scene_document_reader_u32(r,&p.lifetime_ticks) ||
        !henka_scene_document_reader_u32(r,&p.duration_ticks) ||
        !henka_scene_document_reader_float(r,&p.velocity_min.x) ||
        !henka_scene_document_reader_float(r,&p.velocity_min.y) ||
        !henka_scene_document_reader_float(r,&p.velocity_max.x) ||
        !henka_scene_document_reader_float(r,&p.velocity_max.y) ||
        !henka_scene_document_reader_float(r,&p.acceleration.x) ||
        !henka_scene_document_reader_float(r,&p.acceleration.y) ||
        !henka_scene_document_reader_float(r,&p.start_scale) ||
        !henka_scene_document_reader_float(r,&p.end_scale) ||
        !henka_scene_document_reader_float(r,&p.end_alpha) ||
        !henka_scene_document_reader_float(r,&p.spin_min) ||
        !henka_scene_document_reader_float(r,&p.spin_max) ||
        !henka_scene_document_reader_u32(r,&blend) || blend>1U ||
        !henka_scene_document_reader_u32(r,&activation) || activation>HENKA_PARTICLE2D_GRAPH_ENTRY ||
        !henka_scene_document_reader_u64(r,&event_id)) return false;
    p.additive=blend!=0U;
    size_t maximum;
    if (henka_particle2d_validate(&p,&maximum)!=HENKA_SUCCESS) return false;
    out->particle2d=p;out->particle2d_activation=(henka_particle2d_activation)activation;
    out->particle2d_event_id=event_id;return true;
}

static bool henka_scene_document_decode_light2d(henka_scene_document_reader* r,henka_scene_document_light2d* out)
{
    henka_scene_document_light2d l={0};
    uint32_t kind,lo,hi;
    if (!henka_scene_document_reader_u32(r,&kind) || kind<1U || kind>HENKA_DOCUMENT_LIGHT2D_OCCLUDER) return false;
    l.kind=(henka_scene_document_light2d_kind)kind;
    if (l.kind==HENKA_DOCUMENT_LIGHT2D_OCCLUDER)
    {
        if (!henka_scene_document_reader_float(r,&l.half.x) ||
            !henka_scene_document_reader_float(r,&l.half.y) ||
            !henka_scene_document_reader_u32(r,&l.mask)) return false;
    }
    else
    {
        if (!henka_scene_document_reader_float(r,&l.color.x) ||
            !henka_scene_document_reader_float(r,&l.color.y) ||
            !henka_scene_document_reader_float(r,&l.color.z) ||
            !henka_scene_document_reader_u32(r,&lo) || !henka_scene_document_reader_u32(r,&hi)) return false;
        l.minimum_layer=(int32_t)((int64_t)lo-INT64_C(2147483648));
        l.maximum_layer=(int32_t)((int64_t)hi-INT64_C(2147483648));
        if (l.kind==HENKA_DOCUMENT_LIGHT2D_POINT &&
            (!henka_scene_document_reader_float(r,&l.radius) || !henka_scene_document_reader_float(r,&l.intensity) ||
                !henka_scene_document_reader_u32(r,&l.mask))) return false;
    }
    *out=l;return true;
}

static bool henka_scene_document_decode_camera_profile2d(henka_scene_document_reader* r,
    henka_camera2d_profile* out)
{
    henka_camera2d_profile p={0};
    uint32_t flags;
    if (!henka_scene_document_reader_u32(r,&flags) || flags>3U ||
        !henka_scene_document_reader_float(r,&p.follow.dead_zone.x) ||
        !henka_scene_document_reader_float(r,&p.follow.dead_zone.y) ||
        !henka_scene_document_reader_float(r,&p.follow.look_ahead_seconds) ||
        !henka_scene_document_reader_float(r,&p.follow.responsiveness) ||
        !henka_scene_document_reader_float(r,&p.bounds.minimum.x) ||
        !henka_scene_document_reader_float(r,&p.bounds.minimum.y) ||
        !henka_scene_document_reader_float(r,&p.bounds.maximum.x) ||
        !henka_scene_document_reader_float(r,&p.bounds.maximum.y) ||
        !henka_scene_document_reader_float(r,&p.pixels_per_unit) ||
        !henka_scene_document_reader_u32(r,&p.integer_zoom)) return false;
    p.bounded=(flags&1U)!=0U;p.pixel_aligned=(flags&2U)!=0U;
    if ((!p.bounded && (p.bounds.minimum.x!=0 || p.bounds.minimum.y!=0 ||
        p.bounds.maximum.x!=0 || p.bounds.maximum.y!=0)) ||
        (!p.pixel_aligned && (p.pixels_per_unit!=0 || p.integer_zoom!=0)) ||
        henka_camera2d_validate_profile(&p)!=HENKA_SUCCESS) return false;
    *out=p;return true;
}
static bool henka_scene_document_decode_player2d(henka_scene_document_reader* r,
    henka_scene_document_player2d* out)
{
    henka_scene_document_player2d p={0};
    uint32_t mode,follow;
    henka_controller2d_config* c=&p.controller;
    if (!henka_scene_document_reader_u32(r,&mode) || mode>HENKA_CONTROLLER2D_TOP_DOWN ||
        !henka_scene_document_reader_float(r,&c->half.x) ||
        !henka_scene_document_reader_float(r,&c->half.y) ||
        !henka_scene_document_reader_float(r,&c->speed) ||
        !henka_scene_document_reader_float(r,&c->acceleration) ||
        !henka_scene_document_reader_float(r,&c->gravity) ||
        !henka_scene_document_reader_float(r,&c->jump_speed) ||
        !henka_scene_document_reader_float(r,&c->terminal_speed) ||
        !henka_scene_document_reader_u32(r,&c->mask) ||
        !henka_scene_document_reader_u32(r,&c->coyote_ticks) ||
        !henka_scene_document_reader_u32(r,&c->buffer_ticks) ||
        !henka_scene_document_reader_u32(r,&follow) || follow>1U ||
        !henka_scene_document_reader_u64(r,&p.initial_state)) return false;
    const size_t start=r->position;
    if (!henka_scene_document_reader_string(r,p.animation_path,sizeof(p.animation_path)) ||
        strlen(p.animation_path)!=r->position-start-2U) return false;
    c->mode=(henka_controller2d_mode)mode;p.follow_camera=follow!=0U;p.enabled=true;
    *out=p;return true;
}

static bool henka_scene_document_decode_environment(
    henka_scene_document_reader* reader,
    henka_scene_document_environment_value* environment)
{
    uint32_t value;
    uint32_t sun_flags;
    uint32_t moon_flags;
    uint32_t stars_flags;
    uint32_t time_flags;

    if (reader == NULL || environment == NULL ||
        !henka_scene_document_reader_float(reader, &environment->ground_color.x) ||
        !henka_scene_document_reader_float(reader, &environment->ground_color.y) ||
        !henka_scene_document_reader_float(reader, &environment->ground_color.z) ||
        !henka_scene_document_reader_float(reader, &environment->horizon_color.x) ||
        !henka_scene_document_reader_float(reader, &environment->horizon_color.y) ||
        !henka_scene_document_reader_float(reader, &environment->horizon_color.z) ||
        !henka_scene_document_reader_float(reader, &environment->zenith_color.x) ||
        !henka_scene_document_reader_float(reader, &environment->zenith_color.y) ||
        !henka_scene_document_reader_float(reader, &environment->zenith_color.z) ||
        !henka_scene_document_reader_float(reader, &environment->intensity) ||
        !henka_scene_document_reader_float(reader, &environment->hdr_rotation) ||
        !henka_scene_document_reader_u32(reader, &value))
    {
        return false;
    }
    environment->mode = (henka_scene_environment_mode)value;
    if (!henka_scene_document_reader_float(
            reader, &environment->atmosphere.rayleigh_scattering) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.mie_scattering) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.mie_anisotropy) ||
        !henka_scene_document_reader_float(reader, &environment->atmosphere.density) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.turbidity) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.ozone_absorption) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.atmosphere_height) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.planet_radius) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.ground_albedo.x) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.ground_albedo.y) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.ground_albedo.z) ||
        !henka_scene_document_reader_float(
            reader, &environment->atmosphere.horizon_intensity) ||
        !henka_scene_document_reader_u32(reader, &sun_flags) ||
        !henka_scene_document_reader_float(reader, &environment->sun.direction.x) ||
        !henka_scene_document_reader_float(reader, &environment->sun.direction.y) ||
        !henka_scene_document_reader_float(reader, &environment->sun.direction.z) ||
        !henka_scene_document_reader_float(reader, &environment->sun.color.x) ||
        !henka_scene_document_reader_float(reader, &environment->sun.color.y) ||
        !henka_scene_document_reader_float(reader, &environment->sun.color.z) ||
        !henka_scene_document_reader_float(reader, &environment->sun.intensity) ||
        !henka_scene_document_reader_float(reader, &environment->sun.angular_radius) ||
        !henka_scene_document_reader_u32(reader, &moon_flags) ||
        !henka_scene_document_reader_float(reader, &environment->moon.direction.x) ||
        !henka_scene_document_reader_float(reader, &environment->moon.direction.y) ||
        !henka_scene_document_reader_float(reader, &environment->moon.direction.z) ||
        !henka_scene_document_reader_float(reader, &environment->moon.color.x) ||
        !henka_scene_document_reader_float(reader, &environment->moon.color.y) ||
        !henka_scene_document_reader_float(reader, &environment->moon.color.z) ||
        !henka_scene_document_reader_float(reader, &environment->moon.intensity) ||
        !henka_scene_document_reader_float(reader, &environment->moon.angular_radius) ||
        !henka_scene_document_reader_u32(reader, &stars_flags) ||
        !henka_scene_document_reader_float(reader, &environment->stars.intensity) ||
        !henka_scene_document_reader_float(reader, &environment->stars.rotation) ||
        !henka_scene_document_reader_float(reader, &environment->time_of_day_hours) ||
        !henka_scene_document_reader_float(reader, &environment->day_length_seconds) ||
        !henka_scene_document_reader_float(reader, &environment->time_scale) ||
        !henka_scene_document_reader_u32(reader, &time_flags) ||
        (sun_flags & ~(HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED |
            HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_MANUAL_DIRECTION)) != 0U ||
        (moon_flags & ~(HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED |
            HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_MANUAL_DIRECTION)) != 0U ||
        (stars_flags & ~HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED) != 0U ||
        (time_flags & ~HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED) != 0U)
    {
        return false;
    }
    environment->sun.enabled =
        (sun_flags & HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED) != 0U;
    environment->sun.manual_direction =
        (sun_flags & HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_MANUAL_DIRECTION) != 0U;
    environment->moon.enabled =
        (moon_flags & HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED) != 0U;
    environment->moon.manual_direction =
        (moon_flags & HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_MANUAL_DIRECTION) != 0U;
    environment->stars.enabled =
        (stars_flags & HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED) != 0U;
    environment->time_of_day_enabled =
        (time_flags & HENKA_SCENE_DOCUMENT_ENVIRONMENT_FLAG_ENABLED) != 0U;
    return henka_scene_document_validate_environment_value(environment);
}

static bool henka_scene_document_decode_weather(
    henka_scene_document_reader* reader,
    henka_scene_document_environment_value* environment)
{
    uint32_t enabled;
    if (!henka_scene_document_reader_u32(reader, &enabled) ||
        enabled > 1U ||
        !henka_scene_document_reader_float(reader, &environment->clouds.coverage) ||
        !henka_scene_document_reader_float(reader, &environment->clouds.density) ||
        !henka_scene_document_reader_float(reader, &environment->clouds.base_height) ||
        !henka_scene_document_reader_float(reader, &environment->clouds.thickness) ||
        !henka_scene_document_reader_float(reader, &environment->clouds.horizontal_scale) ||
        !henka_scene_document_reader_float(reader, &environment->clouds.wind.x) ||
        !henka_scene_document_reader_float(reader, &environment->clouds.wind.y) ||
        !henka_scene_document_reader_float(reader, &environment->clouds.offset.x) ||
        !henka_scene_document_reader_float(reader, &environment->clouds.offset.y) ||
        !henka_scene_document_reader_float(reader, &environment->clouds.shadow_strength) ||
        !henka_scene_document_reader_float(reader, &environment->aerial_perspective_density))
    {
        return false;
    }
    environment->clouds.enabled = enabled != 0U;
    return henka_scene_document_validate_environment_value(environment);
}

static bool henka_scene_document_decode_render_settings(
    henka_scene_document_reader* reader,
    henka_scene_render_settings* settings)
{
    uint32_t enabled;
    uint32_t mode;
    if (reader == NULL || settings == NULL ||
        !henka_scene_document_reader_float(reader, &settings->light_direction.x) ||
        !henka_scene_document_reader_float(reader, &settings->light_direction.y) ||
        !henka_scene_document_reader_float(reader, &settings->light_direction.z) ||
        !henka_scene_document_reader_float(reader, &settings->light_color.x) ||
        !henka_scene_document_reader_float(reader, &settings->light_color.y) ||
        !henka_scene_document_reader_float(reader, &settings->light_color.z) ||
        !henka_scene_document_reader_float(reader, &settings->light_intensity) ||
        !henka_scene_document_reader_float(reader, &settings->ambient_color.x) ||
        !henka_scene_document_reader_float(reader, &settings->ambient_color.y) ||
        !henka_scene_document_reader_float(reader, &settings->ambient_color.z) ||
        !henka_scene_document_reader_u32(reader, &enabled) || enabled > 1U ||
        !henka_scene_document_reader_u32(reader, &mode) ||
        mode > HENKA_SCENE_FOG_EXPONENTIAL_SQUARED ||
        !henka_scene_document_reader_float(reader, &settings->fog.color.x) ||
        !henka_scene_document_reader_float(reader, &settings->fog.color.y) ||
        !henka_scene_document_reader_float(reader, &settings->fog.color.z) ||
        !henka_scene_document_reader_float(reader, &settings->fog.start_distance) ||
        !henka_scene_document_reader_float(reader, &settings->fog.end_distance) ||
        !henka_scene_document_reader_float(reader, &settings->fog.density))
    {
        return false;
    }
    settings->fog.enabled = enabled != 0U;
    settings->fog.mode = (henka_scene_fog_mode)mode;
    if (henka_scene_render_settings_validate(settings) != HENKA_SUCCESS)
    {
        return false;
    }
    settings->light_direction = henka_vec3_normalize(settings->light_direction);
    return true;
}

static bool henka_scene_document_decode_light(henka_scene_document_reader* reader,
    henka_scene_light_desc* light,bool* out_active)
{
        uint32_t active;
        uint32_t type;
        uint32_t enabled;
        if (!henka_scene_document_reader_u32(reader, &active) || active > 1U ||
            !henka_scene_document_reader_u32(reader, &type) ||
            type > HENKA_SCENE_LIGHT_SPOT ||
            !henka_scene_document_reader_float(reader, &light->position.x) ||
            !henka_scene_document_reader_float(reader, &light->position.y) ||
            !henka_scene_document_reader_float(reader, &light->position.z) ||
            !henka_scene_document_reader_float(reader, &light->direction.x) ||
            !henka_scene_document_reader_float(reader, &light->direction.y) ||
            !henka_scene_document_reader_float(reader, &light->direction.z) ||
            !henka_scene_document_reader_float(reader, &light->color.x) ||
            !henka_scene_document_reader_float(reader, &light->color.y) ||
            !henka_scene_document_reader_float(reader, &light->color.z) ||
            !henka_scene_document_reader_float(reader, &light->intensity) ||
            !henka_scene_document_reader_float(reader, &light->range) ||
            !henka_scene_document_reader_float(reader, &light->inner_cone_cosine) ||
            !henka_scene_document_reader_float(reader, &light->outer_cone_cosine) ||
            !henka_scene_document_reader_u32(reader, &enabled) || enabled > 1U)
        {
            return false;
        }
        *out_active = active != 0U;
        light->type = (henka_scene_light_type)type;
        light->enabled = enabled != 0U;
        if (!*out_active)
        {
            memset(light, 0, sizeof(*light));
        }
        else if (henka_scene_validate_light(light) != HENKA_SUCCESS)
        {
            return false;
        }
    return true;
}
static bool henka_scene_document_decode_render_resources(
    henka_scene_document_reader* reader,henka_scene_render_resources* resources)
{
    uint32_t index;
    if(!reader||!resources)return false;
    *resources=henka_scene_render_resources_default();
    for(index=0U;index<HENKA_SCENE_MAX_LOCAL_LIGHTS;++index)
        if(!henka_scene_document_decode_light(reader,&resources->local_lights[index],&resources->local_light_active[index]))return false;
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        henka_scene_reflection_probe_desc* probe =
            &resources->reflection_probes[index];
        uint32_t active;
        uint32_t enabled;
        uint32_t box_projection;
        if (!henka_scene_document_reader_u32(reader, &active) || active > 1U ||
            !henka_scene_document_reader_float(reader, &probe->position.x) ||
            !henka_scene_document_reader_float(reader, &probe->position.y) ||
            !henka_scene_document_reader_float(reader, &probe->position.z) ||
            !henka_scene_document_reader_float(reader, &probe->extents.x) ||
            !henka_scene_document_reader_float(reader, &probe->extents.y) ||
            !henka_scene_document_reader_float(reader, &probe->extents.z) ||
            !henka_scene_document_reader_float(reader, &probe->influence) ||
            !henka_scene_document_reader_u32(reader, &enabled) || enabled > 1U ||
            !henka_scene_document_reader_u32(reader, &box_projection) || box_projection > 1U)
        {
            return false;
        }
        resources->reflection_probe_active[index] = active != 0U;
        probe->enabled = enabled != 0U;
        probe->box_projection = box_projection != 0U;
        if (!resources->reflection_probe_active[index])
        {
            memset(probe, 0, sizeof(*probe));
        }
    }
    return henka_scene_render_resources_validate(resources) == HENKA_SUCCESS;
}

static bool henka_scene_document_decode_object(
    henka_scene_document_reader* reader,
    henka_scene_document_object* object,
    uint32_t format_version)
{
    uint32_t flags;
    uint32_t value;
    if (reader == NULL || object == NULL)
    {
        return false;
    }
    *object = henka_scene_document_object_default();
    if (!henka_scene_document_reader_u64(reader, &object->id) ||
        (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V6 &&
            !henka_scene_document_reader_u64(reader, &object->parent_id)) ||
        !henka_scene_document_reader_u32(reader, &flags) ||
        (flags & ~HENKA_SCENE_DOCUMENT_KNOWN_FLAGS) != 0U ||
        (format_version<HENKA_SCENE_DOCUMENT_HINGED_DOOR_FORMAT_VERSION &&
            (flags&HENKA_SCENE_DOCUMENT_FLAG_HINGED_DOOR)!=0U) ||
        (format_version<HENKA_SCENE_DOCUMENT_INTERACTION_PROXY_FORMAT_VERSION &&
            (flags&HENKA_SCENE_DOCUMENT_FLAG_INTERACTION_PROXY)!=0U) ||
        (format_version<HENKA_SCENE_DOCUMENT_NATIVE_METADATA_FORMAT_VERSION &&
            (flags&HENKA_SCENE_DOCUMENT_FLAG_NATIVE_METADATA)!=0U) ||
        (format_version<HENKA_SCENE_DOCUMENT_PHYSICS2D_FORMAT_VERSION &&
            (flags & (HENKA_SCENE_DOCUMENT_FLAG_PHYSICS2D_WORLD|HENKA_SCENE_DOCUMENT_FLAG_CONTROLLER2D))!=0U) ||
        ((flags & HENKA_SCENE_DOCUMENT_FLAG_PHYSICS2D_WORLD)!=0U && (flags & HENKA_SCENE_DOCUMENT_FLAG_PLAYER2D)==0U) ||
        (format_version<HENKA_SCENE_DOCUMENT_PASSIVE_ANIMATION2D_FORMAT_VERSION &&
            (flags & HENKA_SCENE_DOCUMENT_FLAG_PASSIVE_ANIMATION2D)!=0U) ||
        (format_version<HENKA_SCENE_DOCUMENT_PARTICLE2D_FORMAT_VERSION &&
            (flags & HENKA_SCENE_DOCUMENT_FLAG_PARTICLE2D)!=0U) ||
        (format_version<HENKA_SCENE_DOCUMENT_CAMERA_PRESENTATION2D_FORMAT_VERSION &&
            (flags & (HENKA_SCENE_DOCUMENT_FLAG_CAMERA_PROFILE2D|HENKA_SCENE_DOCUMENT_FLAG_PARALLAX2D|HENKA_SCENE_DOCUMENT_FLAG_REPEAT2D|HENKA_SCENE_DOCUMENT_FLAG_LIGHT2D))!=0U) ||
        ((flags & HENKA_SCENE_DOCUMENT_FLAG_REPEAT2D)!=0U && (flags & HENKA_SCENE_DOCUMENT_FLAG_PARALLAX2D)==0U) ||
        ((flags & HENKA_SCENE_DOCUMENT_FLAG_CAMERA_PROFILE2D)!=0U &&
            (flags & HENKA_SCENE_DOCUMENT_FLAG_PLAYER2D)==0U) ||
        (format_version<HENKA_SCENE_DOCUMENT_PLAYER2D_FORMAT_VERSION &&
            (flags & HENKA_SCENE_DOCUMENT_FLAG_PLAYER2D)!=0U) ||
        ((flags & HENKA_SCENE_DOCUMENT_FLAG_TILESET2D)!=0U &&
            (format_version<HENKA_SCENE_DOCUMENT_TILESET2D_FORMAT_VERSION ||
                (flags & HENKA_SCENE_DOCUMENT_FLAG_TILEMAP2D)==0U)) ||
        (format_version < HENKA_SCENE_DOCUMENT_TILEMAP2D_FORMAT_VERSION &&
            (flags & HENKA_SCENE_DOCUMENT_FLAG_TILEMAP2D) != 0U) ||
        (format_version < HENKA_SCENE_DOCUMENT_SPRITE2D_FORMAT_VERSION &&
            (flags & HENKA_SCENE_DOCUMENT_FLAG_SPRITE2D) != 0U) ||
        (format_version < HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V3 &&
            (flags & (HENKA_SCENE_DOCUMENT_FLAG_AUDIO_ENABLED |
                HENKA_SCENE_DOCUMENT_FLAG_AUDIO_LOOPING |
                HENKA_SCENE_DOCUMENT_FLAG_AUDIO_SPATIAL)) != 0U) ||
        (format_version < HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V5 &&
            (flags & HENKA_SCENE_DOCUMENT_FLAG_AUDIO_STREAMING) != 0U) ||
        !henka_scene_document_reader_string(reader, object->name, sizeof(object->name)) ||
        !henka_scene_document_reader_float(reader, &object->transform.position.x) ||
        !henka_scene_document_reader_float(reader, &object->transform.position.y) ||
        !henka_scene_document_reader_float(reader, &object->transform.position.z) ||
        !henka_scene_document_reader_float(reader, &object->transform.rotation.x) ||
        !henka_scene_document_reader_float(reader, &object->transform.rotation.y) ||
        !henka_scene_document_reader_float(reader, &object->transform.rotation.z) ||
        !henka_scene_document_reader_float(reader, &object->transform.rotation.w) ||
        !henka_scene_document_reader_float(reader, &object->transform.scale.x) ||
        !henka_scene_document_reader_float(reader, &object->transform.scale.y) ||
        !henka_scene_document_reader_float(reader, &object->transform.scale.z) ||
        !henka_scene_document_reader_u32(reader, &value))
    {
        return false;
    }
    object->source.kind = (henka_scene_document_source_kind)value;
    if (!henka_scene_document_reader_u32(reader, &value)) return false;
    object->source.primitive = (henka_scene_document_primitive_kind)value;
    if (!henka_scene_document_reader_float(reader, &object->source.primitive_dimensions.x) ||
        !henka_scene_document_reader_float(reader, &object->source.primitive_dimensions.y) ||
        !henka_scene_document_reader_float(reader, &object->source.primitive_dimensions.z) ||
        !henka_scene_document_reader_string(reader, object->source.path, sizeof(object->source.path)) ||
        !henka_scene_document_reader_u32(reader, &value)) return false;
    object->source.asset_kind = (henka_scene_document_asset_kind)value;
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V15 &&
        (!henka_scene_document_reader_u64(
            reader, &object->source.prefab_instance_root_id) ||
         !henka_scene_document_reader_u64(
            reader, &object->source.prefab_source_id) ||
            !henka_scene_document_reader_u64(
                reader, &object->source.prefab_source_revision)))
    {
        return false;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V16)
    {
        uint32_t override_flag;
        if (!henka_scene_document_reader_u32(reader, &override_flag) ||
            override_flag > 1U ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.position.x) ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.position.y) ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.position.z) ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.rotation.x) ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.rotation.y) ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.rotation.z) ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.rotation.w) ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.scale.x) ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.scale.y) ||
            !henka_scene_document_reader_float(
                reader, &object->source.prefab_local_transform.scale.z))
        {
            return false;
        }
        object->source.prefab_local_transform_override = override_flag != 0U;
    }
    if (!henka_scene_document_reader_string(reader, object->renderer.material_path, sizeof(object->renderer.material_path)) ||
        !henka_scene_document_reader_float(reader, &object->renderer.base_color.x) ||
        !henka_scene_document_reader_float(reader, &object->renderer.base_color.y) ||
        !henka_scene_document_reader_float(reader, &object->renderer.base_color.z) ||
        !henka_scene_document_reader_float(reader, &object->renderer.base_color.w) ||
        !henka_scene_document_reader_float(reader, &object->renderer.metallic) ||
        !henka_scene_document_reader_float(reader, &object->renderer.roughness) ||
        !henka_scene_document_reader_float(reader, &object->renderer.emissive.x) ||
        !henka_scene_document_reader_float(reader, &object->renderer.emissive.y) ||
        !henka_scene_document_reader_float(reader, &object->renderer.emissive.z) ||
        !henka_scene_document_reader_float(reader, &object->renderer.emissive_strength))
    {
        return false;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V9)
    {
        uint32_t material_flags;
        if (!henka_scene_document_reader_u32(reader, &value)) return false;
        object->renderer.material_type = (henka_material_type)value;
        if (!henka_scene_document_reader_u32(reader, &value)) return false;
        object->renderer.alpha_mode = (henka_material_alpha_mode)value;
        if (!henka_scene_document_reader_u32(reader, &value)) return false;
        object->renderer.base_color_uv_set = (int)value;
        if (!henka_scene_document_reader_u32(reader, &value)) return false;
        object->renderer.normal_uv_set = (int)value;
        if (!henka_scene_document_reader_u32(reader, &value)) return false;
        object->renderer.metallic_roughness_uv_set = (int)value;
        if (!henka_scene_document_reader_u32(reader, &value)) return false;
        object->renderer.occlusion_uv_set = (int)value;
        if (!henka_scene_document_reader_u32(reader, &value)) return false;
        object->renderer.emissive_uv_set = (int)value;
        if (!henka_scene_document_reader_u32(reader, &value)) return false;
        object->renderer.transmission_uv_set = (int)value;
        if (!henka_scene_document_reader_u32(reader, &value)) return false;
        object->renderer.thickness_uv_set = (int)value;
        if (!henka_scene_document_reader_float(reader, &object->renderer.specular_factor) ||
            !henka_scene_document_reader_float(reader, &object->renderer.specular_color.x) ||
            !henka_scene_document_reader_float(reader, &object->renderer.specular_color.y) ||
            !henka_scene_document_reader_float(reader, &object->renderer.specular_color.z) ||
            !henka_scene_document_reader_float(reader, &object->renderer.ior) ||
            !henka_scene_document_reader_float(reader, &object->renderer.transmission) ||
            !henka_scene_document_reader_float(reader, &object->renderer.thickness) ||
            !henka_scene_document_reader_float(reader, &object->renderer.attenuation_distance) ||
            !henka_scene_document_reader_float(reader, &object->renderer.attenuation_color.x) ||
            !henka_scene_document_reader_float(reader, &object->renderer.attenuation_color.y) ||
            !henka_scene_document_reader_float(reader, &object->renderer.attenuation_color.z) ||
            !henka_scene_document_reader_float(reader, &object->renderer.subsurface) ||
            !henka_scene_document_reader_float(reader, &object->renderer.subsurface_color.x) ||
            !henka_scene_document_reader_float(reader, &object->renderer.subsurface_color.y) ||
            !henka_scene_document_reader_float(reader, &object->renderer.subsurface_color.z) ||
            !henka_scene_document_reader_float(reader, &object->renderer.normal_scale) ||
            !henka_scene_document_reader_float(reader, &object->renderer.occlusion_strength) ||
            !henka_scene_document_reader_float(reader, &object->renderer.clearcoat) ||
            !henka_scene_document_reader_float(reader, &object->renderer.clearcoat_roughness) ||
            !henka_scene_document_reader_float(reader, &object->renderer.alpha_cutoff) ||
            !henka_scene_document_reader_float(reader, &object->renderer.sheen_color.x) ||
            !henka_scene_document_reader_float(reader, &object->renderer.sheen_color.y) ||
            !henka_scene_document_reader_float(reader, &object->renderer.sheen_color.z) ||
            !henka_scene_document_reader_float(reader, &object->renderer.sheen_roughness) ||
            !henka_scene_document_reader_u32(reader, &material_flags) ||
            (material_flags & ~UINT32_C(0x3F)) != 0U)
        {
            return false;
        }
        object->renderer.use_lighting = (material_flags & (UINT32_C(1) << 0U)) != 0U;
        object->renderer.depth_test = (material_flags & (UINT32_C(1) << 1U)) != 0U;
        object->renderer.double_sided = (material_flags & (UINT32_C(1) << 2U)) != 0U;
        object->renderer.cast_shadows = (material_flags & (UINT32_C(1) << 3U)) != 0U;
        object->renderer.receive_shadows = (material_flags & (UINT32_C(1) << 4U)) != 0U;
        object->renderer.use_texture = (material_flags & (UINT32_C(1) << 5U)) != 0U;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V13)
    {
        if (!henka_scene_document_reader_u32(
                reader,
                &object->renderer.texture_override_mask) ||
            (object->renderer.texture_override_mask &
                ~HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_KNOWN_MASK) != 0U ||
            !henka_scene_document_reader_string(
                reader,
                object->renderer.base_color_texture_path,
                sizeof(object->renderer.base_color_texture_path)) ||
            !henka_scene_document_reader_string(
                reader,
                object->renderer.normal_texture_path,
                sizeof(object->renderer.normal_texture_path)) ||
            !henka_scene_document_reader_string(
                reader,
                object->renderer.metallic_roughness_texture_path,
                sizeof(object->renderer.metallic_roughness_texture_path)) ||
            !henka_scene_document_reader_string(
                reader,
                object->renderer.occlusion_texture_path,
                sizeof(object->renderer.occlusion_texture_path)) ||
            !henka_scene_document_reader_string(
                reader,
                object->renderer.emissive_texture_path,
                sizeof(object->renderer.emissive_texture_path)) ||
            !henka_scene_document_reader_string(
                reader,
                object->renderer.transmission_texture_path,
                sizeof(object->renderer.transmission_texture_path)) ||
            !henka_scene_document_reader_string(
                reader,
                object->renderer.thickness_texture_path,
                sizeof(object->renderer.thickness_texture_path)))
        {
            return false;
        }
    }
    if (flags & HENKA_SCENE_DOCUMENT_FLAG_DESCRIPTORS)
    {
        uint32_t mask;
        if (format_version < HENKA_SCENE_DOCUMENT_DESCRIPTOR_FORMAT_VERSION ||
            !henka_scene_document_reader_u32(reader, &mask) || !mask ||
            (mask & ~object->renderer.texture_override_mask)) return false;
        object->renderer.texture_descriptor_mask = mask;
        for (size_t i = 0U; i < 7U; ++i)
        {
            uint32_t descriptor_flags;
            if ((mask & (UINT32_C(1) << i)) &&
                (!henka_scene_document_decode_descriptor(reader, &object->renderer.texture_descriptors[i],
                    &descriptor_flags) || descriptor_flags > 3U)) return false;
        }
    }
    if (!henka_scene_document_reader_float(reader, &object->interaction.max_distance) ||
        !henka_scene_document_reader_string(reader, object->interaction.prompt, sizeof(object->interaction.prompt)) ||
        ((flags&HENKA_SCENE_DOCUMENT_FLAG_INTERACTION_PROXY)!=0U &&
            (!henka_scene_document_reader_u64(reader,&object->interaction.proxy_parent_id) ||
             object->interaction.proxy_parent_id==HENKA_INVALID_SCENE_DOCUMENT_ID))) return false;
    if((flags&HENKA_SCENE_DOCUMENT_FLAG_HINGED_DOOR)!=0U)
    {
        henka_scene_document_hinged_door* door=&object->hinged_door;
        door->enabled=true;
        if(!henka_scene_document_reader_float(reader,&door->hinge_local.x) ||
           !henka_scene_document_reader_float(reader,&door->hinge_local.y) ||
           !henka_scene_document_reader_float(reader,&door->hinge_local.z) ||
           !henka_scene_document_reader_float(reader,&door->rotation_local.x) ||
           !henka_scene_document_reader_float(reader,&door->rotation_local.y) ||
           !henka_scene_document_reader_float(reader,&door->rotation_local.z) ||
           !henka_scene_document_reader_u32(reader,&door->duration_ticks)) return false;
    }
    if (!henka_scene_document_reader_u32(reader, &value)) return false;
    object->physics.body_type = (henka_physics_body_type)value;
    if (!henka_scene_document_reader_u32(reader, &value)) return false;
    object->physics.shape = (henka_physics_shape_type)value;
    if (object->physics.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX &&
        format_version<HENKA_SCENE_DOCUMENT_ORIENTED_BOX_FORMAT_VERSION) return false;
    if (object->physics.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH &&
        format_version<HENKA_SCENE_DOCUMENT_NATIVE_TRIANGLE_FORMAT_VERSION) return false;
    if (!henka_scene_document_reader_float(reader, &object->physics.collider_offset.x) ||
        !henka_scene_document_reader_float(reader, &object->physics.collider_offset.y) ||
        !henka_scene_document_reader_float(reader, &object->physics.collider_offset.z) ||
        !henka_scene_document_reader_float(reader, &object->physics.sphere_radius) ||
        (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V14 &&
            (!henka_scene_document_reader_float(
                reader, &object->physics.capsule_radius) ||
             !henka_scene_document_reader_float(
                reader, &object->physics.capsule_half_height))) ||
        !henka_scene_document_reader_float(reader, &object->physics.box_half_extents.x) ||
        !henka_scene_document_reader_float(reader, &object->physics.box_half_extents.y) ||
        !henka_scene_document_reader_float(reader, &object->physics.box_half_extents.z) ||
        !henka_scene_document_reader_float(reader, &object->physics.mass) ||
        !henka_scene_document_reader_float(reader, &object->physics.material.restitution) ||
        !henka_scene_document_reader_float(reader, &object->physics.material.static_friction) ||
        !henka_scene_document_reader_float(reader, &object->physics.material.dynamic_friction) ||
        !henka_scene_document_reader_float(reader, &object->physics.material.linear_damping) ||
        !henka_scene_document_reader_float(reader, &object->physics.material.angular_damping) ||
        !henka_scene_document_reader_u32(reader, &object->physics.layer) ||
        !henka_scene_document_reader_u32(reader, &object->physics.mask) ||
        (format_version < HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V14 &&
            object->physics.shape == HENKA_PHYSICS_SHAPE_CAPSULE)) return false;
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V3)
    {
        uint32_t audio_bus;
        if (!henka_scene_document_reader_string(
                reader,
                object->audio.clip_path,
                sizeof(object->audio.clip_path)) ||
            !henka_scene_document_reader_u32(reader, &audio_bus) ||
            !henka_scene_document_reader_float(reader, &object->audio.gain) ||
            !henka_scene_document_reader_float(reader, &object->audio.pitch) ||
            !henka_scene_document_reader_float(
                reader,
                &object->audio.min_distance) ||
            !henka_scene_document_reader_float(
                reader,
                &object->audio.max_distance))
        {
            return false;
        }
        object->audio.bus = (henka_audio_bus)audio_bus;
        object->audio.enabled =
            (flags & HENKA_SCENE_DOCUMENT_FLAG_AUDIO_ENABLED) != 0U;
        object->audio.looping =
            (flags & HENKA_SCENE_DOCUMENT_FLAG_AUDIO_LOOPING) != 0U;
        object->audio.spatial =
            (flags & HENKA_SCENE_DOCUMENT_FLAG_AUDIO_SPATIAL) != 0U;
        object->audio.streaming =
            (flags & HENKA_SCENE_DOCUMENT_FLAG_AUDIO_STREAMING) != 0U;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V2)
    {
        uint32_t behavior_count;
        if (!henka_scene_document_reader_u32(reader, &behavior_count) ||
            behavior_count > HENKA_SCENE_DOCUMENT_MAX_BEHAVIORS_PER_OBJECT)
        {
            return false;
        }
        object->behavior_count = (size_t)behavior_count;
        for (size_t behavior_index = 0U;
             behavior_index < object->behavior_count;
             ++behavior_index)
        {
            uint32_t behavior_flags;
            uint32_t language;
            henka_scene_document_behavior* behavior = &object->behaviors[behavior_index];
            if (!henka_scene_document_reader_u32(reader, &behavior_flags) ||
                (behavior_flags & ~HENKA_SCENE_DOCUMENT_BEHAVIOR_KNOWN_FLAGS) != 0U ||
                !henka_scene_document_reader_u64(reader, &behavior->id) ||
                !henka_scene_document_reader_u32(reader, &language) ||
                !henka_scene_document_reader_string(
                    reader,
                    behavior->asset_path,
                    sizeof(behavior->asset_path)))
            {
                return false;
            }
            behavior->enabled = (behavior_flags & HENKA_SCENE_DOCUMENT_BEHAVIOR_FLAG_ENABLED) != 0U;
            behavior->language = (henka_script_language)language;
        }
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V8 &&
        (!henka_scene_document_reader_float(
            reader, &object->character_controller.radius) ||
            !henka_scene_document_reader_float(
                reader, &object->character_controller.half_height) ||
            !henka_scene_document_reader_float(
                reader, &object->character_controller.max_speed) ||
            !henka_scene_document_reader_float(
                reader, &object->character_controller.jump_speed) ||
            !henka_scene_document_reader_float(
                reader, &object->character_controller.acceleration) ||
            !henka_scene_document_reader_float(
                reader, &object->character_controller.deceleration) ||
            !henka_scene_document_reader_float(
                reader, &object->character_controller.air_control) ||
            !henka_scene_document_reader_float(
                reader, &object->character_controller.slope_limit_degrees) ||
            !henka_scene_document_reader_u32(
                reader, &object->character_controller.layer) ||
            !henka_scene_document_reader_u32(
                reader, &object->character_controller.mask)))
    {
        return false;
    }
    object->visible = (flags & HENKA_SCENE_DOCUMENT_FLAG_VISIBLE) != 0U;
    object->renderer.enabled = (flags & HENKA_SCENE_DOCUMENT_FLAG_RENDERER_ENABLED) != 0U;
    object->renderer.material_override = (flags & HENKA_SCENE_DOCUMENT_FLAG_MATERIAL_OVERRIDE) != 0U;
    object->interaction.enabled = (flags & HENKA_SCENE_DOCUMENT_FLAG_INTERACTION_ENABLED) != 0U;
    object->physics.enabled = (flags & HENKA_SCENE_DOCUMENT_FLAG_PHYSICS_ENABLED) != 0U;
    object->physics.is_trigger = (flags & HENKA_SCENE_DOCUMENT_FLAG_TRIGGER) != 0U;
    object->character_controller.enabled =
        (flags & HENKA_SCENE_DOCUMENT_FLAG_CHARACTER_CONTROLLER_ENABLED) != 0U;
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_SPRITE2D) != 0U &&
        !henka_scene_document_decode_sprite2d(reader, &object->sprite2d)) return false;
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_TILEMAP2D) != 0U &&
        !henka_scene_document_decode_tilemap2d(reader,&object->tilemap2d)) return false;
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_TILESET2D)!=0U)
    {
        const size_t start=reader->position;
        if (!henka_scene_document_reader_string(reader,object->tilemap2d.tileset_path,sizeof(object->tilemap2d.tileset_path)) ||
            !object->tilemap2d.tileset_path[0] || strlen(object->tilemap2d.tileset_path)!=reader->position-start-2U)
            return false;
    }
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_PLAYER2D)!=0U &&
        !henka_scene_document_decode_player2d(reader,&object->player2d)) return false;
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_CAMERA_PROFILE2D)!=0U)
    {
        if (!henka_scene_document_decode_camera_profile2d(reader,&object->player2d.camera_profile)) return false;
        object->player2d.camera_profile_enabled=true;
    }
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_PARALLAX2D)!=0U)
    {
        if (!henka_scene_document_reader_float(reader,&object->parallax2d_factor.x) ||
            !henka_scene_document_reader_float(reader,&object->parallax2d_factor.y)) return false;
        object->parallax2d_enabled=true;
        if ((flags & HENKA_SCENE_DOCUMENT_FLAG_REPEAT2D)!=0U)
        {
            uint32_t axes;
            if (!henka_scene_document_reader_u32(reader,&axes) || !axes || axes>3U) return false;
            object->parallax2d_repeat_x=(axes&1U)!=0U;
            object->parallax2d_repeat_y=(axes&2U)!=0U;
        }
    }
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_LIGHT2D)!=0U &&
        !henka_scene_document_decode_light2d(reader,&object->light2d)) return false;
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_PARTICLE2D)!=0U)
    {
        if (!henka_scene_document_decode_particle2d(reader,object)) return false;
        object->particle2d_enabled=true;
    }
    if ((flags & HENKA_SCENE_DOCUMENT_FLAG_PASSIVE_ANIMATION2D)!=0U)
    {
        const size_t start=reader->position;
        if (!henka_scene_document_reader_string(reader,object->animation2d_path,sizeof(object->animation2d_path)) ||
            strlen(object->animation2d_path)!=reader->position-start-2U ||
            !henka_scene_document_reader_u64(reader,&object->animation2d_initial_state) ||
            !henka_scene_document_reader_u32(reader,&object->animation2d_flags)) return false;
        object->animation2d_enabled=true;
    }
    if (flags & HENKA_SCENE_DOCUMENT_FLAG_PHYSICS2D_WORLD)
    {
        const size_t start=reader->position;
        if (!henka_scene_document_reader_string(reader,object->player2d.physics_world_path,sizeof(object->player2d.physics_world_path)) ||
            !object->player2d.physics_world_path[0] || strlen(object->player2d.physics_world_path)!=reader->position-start-2U ||
            !henka_scene_document_reader_u32(reader,&object->player2d.collision_layer) ||
            !henka_scene_document_reader_float(reader,&object->player2d.collision_friction)) return false;
    }
    if (flags & HENKA_SCENE_DOCUMENT_FLAG_CONTROLLER2D)
    {
        henka_scene_document_controller2d* a=&object->controller2d;
        henka_controller2d_config* c=&a->config;
        uint32_t mode;
        if (!henka_scene_document_reader_u32(reader,&mode) || mode>HENKA_CONTROLLER2D_TOP_DOWN ||
            !henka_scene_document_reader_float(reader,&c->half.x) || !henka_scene_document_reader_float(reader,&c->half.y) ||
            !henka_scene_document_reader_float(reader,&c->speed) || !henka_scene_document_reader_float(reader,&c->acceleration) ||
            !henka_scene_document_reader_float(reader,&c->gravity) || !henka_scene_document_reader_float(reader,&c->jump_speed) ||
            !henka_scene_document_reader_float(reader,&c->terminal_speed) || !henka_scene_document_reader_u32(reader,&c->mask) ||
            !henka_scene_document_reader_u32(reader,&c->coyote_ticks) || !henka_scene_document_reader_u32(reader,&c->buffer_ticks) ||
            !henka_scene_document_reader_u32(reader,&a->collision_layer) || !henka_scene_document_reader_float(reader,&a->collision_friction)) return false;
        c->mode=(henka_controller2d_mode)mode;a->enabled=true;
    }
    if (flags&HENKA_SCENE_DOCUMENT_FLAG_NATIVE_METADATA)
    {
        const size_t start=reader->position;
        if (!henka_scene_document_reader_string(reader,object->source.native_metadata_path,
                sizeof(object->source.native_metadata_path)) || !object->source.native_metadata_path[0] ||
            strlen(object->source.native_metadata_path)!=reader->position-start-2U) return false;
        if (object->physics.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH &&
            format_version<HENKA_SCENE_DOCUMENT_MATERIAL_TRIANGLE_FORMAT_VERSION) return false;
    }
    return henka_scene_document_validate_object(object) == HENKA_SUCCESS;
}

static bool henka_scene_document_make_payload(
    const henka_scene_document_storage* storage,
    uint8_t** out_payload,
    size_t* out_size)
{
    size_t payload_size;
    size_t index;
    henka_scene_document_writer writer;
    uint8_t* payload;
    if (!henka_scene_document_payload_size(storage, &payload_size) || out_payload == NULL || out_size == NULL)
    {
        return false;
    }
    payload = (uint8_t*)henka_malloc(payload_size == 0U ? 1U : payload_size);
    if (payload == NULL)
    {
        return false;
    }
    writer = (henka_scene_document_writer){payload, payload_size, 0U, false};
    for (index = 0U; index < storage->object_count; ++index)
    {
        henka_scene_document_encode_object(&writer, &storage->objects[index]);
    }
    henka_scene_document_writer_float(&writer, storage->audio_listener.position.x);
    henka_scene_document_writer_float(&writer, storage->audio_listener.position.y);
    henka_scene_document_writer_float(&writer, storage->audio_listener.position.z);
    henka_scene_document_writer_float(&writer, storage->audio_listener.forward.x);
    henka_scene_document_writer_float(&writer, storage->audio_listener.forward.y);
    henka_scene_document_writer_float(&writer, storage->audio_listener.forward.z);
    henka_scene_document_writer_float(&writer, storage->audio_listener.up.x);
    henka_scene_document_writer_float(&writer, storage->audio_listener.up.y);
    henka_scene_document_writer_float(&writer, storage->audio_listener.up.z);
    henka_scene_document_writer_u32(&writer, storage->has_camera ? 1U : 0U);
    if (storage->has_camera)
    {
        henka_scene_document_writer_float(&writer, storage->camera.position.x);
        henka_scene_document_writer_float(&writer, storage->camera.position.y);
        henka_scene_document_writer_float(&writer, storage->camera.position.z);
        henka_scene_document_writer_float(&writer, storage->camera.yaw_radians);
        henka_scene_document_writer_float(&writer, storage->camera.pitch_radians);
        henka_scene_document_writer_float(&writer, storage->camera.roll_radians);
        henka_scene_document_writer_u32(&writer, (uint32_t)storage->camera.projection_mode);
        henka_scene_document_writer_float(&writer, storage->camera.field_of_view_radians);
        henka_scene_document_writer_float(&writer, storage->camera.orthographic_height);
        henka_scene_document_writer_float(&writer, storage->camera.near_plane);
        henka_scene_document_writer_float(&writer, storage->camera.far_plane);
        henka_scene_document_writer_float(&writer, storage->camera.aspect_ratio);
        henka_scene_document_writer_float(&writer, storage->camera.movement_speed);
        henka_scene_document_writer_float(&writer, storage->camera.fast_movement_multiplier);
    }
    henka_scene_document_encode_environment(&writer, &storage->environment);
    henka_scene_document_encode_render_settings(&writer, &storage->render_settings);
    henka_scene_document_encode_render_resources(&writer, &storage->render_resources);
    henka_scene_document_encode_weather(&writer, &storage->environment);
    henka_scene_document_writer_float(&writer, storage->environment.moon_dark_fraction);
    henka_scene_document_writer_string(&writer, storage->scene_name);
    const bool weather=henka_scene_document_writer_version(storage)>=HENKA_SCENE_DOCUMENT_PRECIPITATION_FORMAT_VERSION;
    if(storage->extended_lights.count || weather){
        henka_scene_document_writer_u32(&writer,(uint32_t)storage->extended_lights.count);
        for(size_t i=0;i<storage->extended_lights.count;++i){
            const henka_scene_light_entry* entry=&storage->extended_lights.entries[i];
            henka_scene_document_writer_u32(&writer,entry->index);
            henka_scene_document_encode_light(&writer,&entry->light,true);
        }
    }
    if(weather)
    {
        const henka_scene_precipitation_desc* p=&storage->precipitation;
        const float fields[]={p->rain,p->snow,p->wind.x,p->wind.y,
            p->rain_offset.x,p->rain_offset.y,p->rain_offset.z,
            p->snow_offset.x,p->snow_offset.y,p->snow_offset.z,p->storm_strength,p->storm_phase};
        for(size_t i=0;i<sizeof(fields)/sizeof(fields[0]);++i)
            henka_scene_document_writer_float(&writer,fields[i]);
    }
    const size_t profiles=henka_scene_document_spot_cutoff_count(storage);
    if(henka_scene_document_writer_version(storage)>=HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_FORMAT_VERSION)
    {
        henka_scene_document_writer_u32(&writer,(uint32_t)profiles);
        for(uint32_t i=0;i<HENKA_SCENE_MAX_LOCAL_LIGHTS;++i)
        {
            const henka_scene_spot_cutoff* c=&storage->render_resources.local_lights[i].upper_cutoff;
            if(storage->render_resources.local_light_active[i]&&c->enabled)
                henka_scene_document_encode_spot_cutoff(&writer,i,c);
        }
        for(size_t i=0;i<storage->extended_lights.count;++i)
        {
            const henka_scene_light_entry* e=&storage->extended_lights.entries[i];
            if(e->light.upper_cutoff.enabled)
                henka_scene_document_encode_spot_cutoff(&writer,e->index,&e->light.upper_cutoff);
        }
    }
    if(storage->weather_binding.relative_path[0])
    {
        henka_scene_document_writer_string(&writer,storage->weather_binding.relative_path);
        henka_scene_document_writer_u64(&writer,storage->weather_binding.initial_tick);
    }
    if (writer.failed || writer.position != payload_size)
    {
        henka_free(payload);
        return false;
    }
    *out_payload = payload;
    *out_size = payload_size;
    return true;
}

henka_result henka_scene_document_content_equal(
    const henka_scene_document* left,
    const henka_scene_document* right,
    bool* out_equal)
{
    uint8_t* left_payload = NULL;
    uint8_t* right_payload = NULL;
    size_t left_size = 0U;
    size_t right_size = 0U;
    henka_result result;

    if (out_equal != NULL)
    {
        *out_equal = false;
    }
    if (left == NULL || left->storage == NULL || right == NULL ||
        right->storage == NULL || out_equal == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_scene_document_validate(left);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_scene_document_validate(right);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    /* These fields are encoded in the scene-file header rather than payload.
     * Compare them before allocating canonical payload buffers. */
    if (left->storage->object_count != right->storage->object_count ||
        left->storage->next_id != right->storage->next_id)
    {
        return HENKA_SUCCESS;
    }
    if (!henka_scene_document_make_payload(
            left->storage, &left_payload, &left_size) ||
        !henka_scene_document_make_payload(
            right->storage, &right_payload, &right_size))
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    *out_equal = left_size == right_size &&
        memcmp(left_payload, right_payload, left_size) == 0;
    result = HENKA_SUCCESS;

cleanup:
    henka_free(right_payload);
    henka_free(left_payload);
    return result;
}

static FILE* henka_scene_document_open_file(const char* path, const char* mode)
{
    FILE* file = NULL;
#if defined(_WIN32)
    if (fopen_s(&file, path, mode) != 0) return NULL;
#else
    file = fopen(path, mode);
#endif
    return file;
}

henka_result henka_scene_document_save_file(
    const henka_scene_document* document,
    const char* project_root,
    const char* relative_path)
{
    char* path = NULL;
    char* temporary_relative_path = NULL;
    char* temporary_path = NULL;
    uint8_t* payload = NULL;
    size_t payload_size = 0U;
    uint8_t header[HENKA_SCENE_DOCUMENT_HEADER_BYTES];
    FILE* file = NULL;
    henka_result result = HENKA_SUCCESS;
    size_t relative_length;
    bool owns_temporary = false;

    if (document == NULL || project_root == NULL || relative_path == NULL || relative_path[0] == '\0' ||
        henka_scene_document_validate(document) != HENKA_SUCCESS)
    {
        henka_free(path);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result=weather_binding_verify(document->storage,project_root,NULL);
    if(result!=HENKA_SUCCESS) return result;
    /* Historical structural files remain readable for repair; do not
     * publish a new scene that runtime presentation is guaranteed to reject. */
    for (size_t index = 0U; index < document->storage->object_count; ++index)
    {
        const henka_scene_document_object* object = &document->storage->objects[index];
        result = henka_scene_transform_validate(object->transform);
        if (result != HENKA_SUCCESS) return result;
        if (object->parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
        {
            const size_t parent_index = henka_scene_document_find_index(document->storage, object->parent_id);
            if (parent_index == SIZE_MAX || henka_scene_parent_transform_validate(
                    document->storage->objects[parent_index].transform) != HENKA_SUCCESS)
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    result = henka_path_resolve_confined(project_root, relative_path, &path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(path);
        return result;
    }
    if(document->storage->weather_binding.relative_path[0])
    {
        char* dependency_path=NULL;
        result=henka_path_resolve_confined(project_root,document->storage->weather_binding.relative_path,&dependency_path);
        if(result!=HENKA_SUCCESS) { henka_free(path); return result; }
        /* Compare normalized paths case-insensitively for portability. Do not
         * let an HSCN save atomically replace its own HWTK dependency. */
        size_t i=0U;
        for(;;++i)
        {
            unsigned char a=(unsigned char)path[i],b=(unsigned char)dependency_path[i];
            if(a>='A'&&a<='Z') a=(unsigned char)(a-'A'+'a');
            if(b>='A'&&b<='Z') b=(unsigned char)(b-'A'+'a');
            if(a!=b||!a) break;
        }
        const bool same=path[i]=='\0'&&dependency_path[i]=='\0';
        henka_free(dependency_path);
        if(same) { henka_free(path); return HENKA_ERROR_INVALID_ARGUMENT; }
    }
    if (!henka_scene_document_make_payload(document->storage, &payload, &payload_size))
    {
        henka_free(path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    relative_length = strlen(relative_path);
    if (relative_length > SIZE_MAX - 5U)
    {
        result = HENKA_ERROR_NUMERIC_RANGE;
        goto save_cleanup;
    }
    temporary_relative_path = (char*)henka_malloc(relative_length + 5U);
    if (temporary_relative_path == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto save_cleanup;
    }
    memcpy(temporary_relative_path, relative_path, relative_length);
    memcpy(temporary_relative_path + relative_length, ".tmp", 5U);
    result = henka_path_resolve_confined(project_root, temporary_relative_path, &temporary_path);
    if (result != HENKA_SUCCESS)
    {
        goto save_cleanup;
    }
    result = henka_path_ensure_parent_directory(path);
    if (result != HENKA_SUCCESS)
    {
        goto save_cleanup;
    }
    memset(header, 0, sizeof(header));
    header[0] = HENKA_SCENE_DOCUMENT_MAGIC_0;
    header[1] = HENKA_SCENE_DOCUMENT_MAGIC_1;
    header[2] = HENKA_SCENE_DOCUMENT_MAGIC_2;
    header[3] = HENKA_SCENE_DOCUMENT_MAGIC_3;
    henka_scene_document_write_u32(header + 4U, henka_scene_document_writer_version(document->storage));
    henka_scene_document_write_u32(header + 8U, HENKA_SCENE_DOCUMENT_HEADER_BYTES);
    henka_scene_document_write_u64(header + 12U, (uint64_t)payload_size);
    henka_scene_document_write_u32(header + 20U, (uint32_t)document->storage->object_count);
    henka_scene_document_write_u64(header + 24U, document->storage->next_id);
    henka_scene_document_write_u32(header + 32U, henka_scene_document_checksum(payload, payload_size));
    /* Never truncate or remove an existing sibling temporary file. */
    file = henka_scene_document_open_file(temporary_path, "wbx");
    if (file == NULL)
    {
        result = HENKA_ERROR_PLATFORM;
        goto save_cleanup;
    }
    owns_temporary = true;
    if (fwrite(header, 1U, sizeof(header), file) != sizeof(header) ||
        fwrite(payload, 1U, payload_size, file) != payload_size || fflush(file) != 0)
    {
        fclose(file);
        file = NULL;
        result = HENKA_ERROR_PLATFORM;
        goto save_cleanup;
    }
    if (fclose(file) != 0)
    {
        file = NULL;
        result = HENKA_ERROR_PLATFORM;
        goto save_cleanup;
    }
    file = NULL;
    result = henka_file_atomic_replace(temporary_path, path);
    if (result == HENKA_SUCCESS) owns_temporary = false;

save_cleanup:
    if (file != NULL) fclose(file);
    if (owns_temporary) (void)remove(temporary_path);
    henka_free(payload);
    henka_free(temporary_path);
    henka_free(temporary_relative_path);
    henka_free(path);
    return result;
}

static henka_result henka_scene_document_read_file(
    const char* path,
    uint8_t** out_data,
    size_t* out_size)
{
    FILE* file;
    long length;
    uint8_t* data;
    size_t size;
    if (path == NULL || out_data == NULL || out_size == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_data = NULL;
    *out_size = 0U;
    file = henka_scene_document_open_file(path, "rb");
    if (file == NULL || fseek(file, 0L, SEEK_END) != 0)
    {
        if (file != NULL) fclose(file);
        return HENKA_ERROR_PLATFORM;
    }
    length = ftell(file);
    if (length < (long)HENKA_SCENE_DOCUMENT_HEADER_BYTES ||
        (uint64_t)length > HENKA_SCENE_DOCUMENT_MAX_FILE_BYTES ||
        fseek(file, 0L, SEEK_SET) != 0)
    {
        fclose(file);
        return HENKA_ERROR_LIMIT;
    }
    size = (size_t)length;
    data = (uint8_t*)henka_malloc(size);
    if (data == NULL)
    {
        fclose(file);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    const size_t read_size = fread(data, 1U, size, file);
    const int close_result = fclose(file);
    if (read_size != size || close_result != 0)
    {
        henka_free(data);
        return HENKA_ERROR_PLATFORM;
    }
    *out_data = data;
    *out_size = size;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document_load_file(
    henka_scene_document* document,
    const char* project_root,
    const char* relative_path)
{
    char* path = NULL;
    uint8_t* data = NULL;
    size_t size = 0U;
    henka_scene_document_storage* candidate = NULL;
    henka_scene_document_reader reader;
    uint64_t payload_size;
    uint64_t next_id;
    uint32_t format_version;
    uint32_t object_count;
    uint32_t checksum;
    size_t index;
    henka_result result;

    if (document == NULL || document->storage == NULL || project_root == NULL || relative_path == NULL ||
        relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_path_resolve_confined(project_root, relative_path, &path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(path);
        return result;
    }
    result = henka_scene_document_read_file(path, &data, &size);
    henka_free(path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    format_version = henka_scene_document_read_u32(data + 4U);
    if (data[0] != HENKA_SCENE_DOCUMENT_MAGIC_0 || data[1] != HENKA_SCENE_DOCUMENT_MAGIC_1 ||
        data[2] != HENKA_SCENE_DOCUMENT_MAGIC_2 || data[3] != HENKA_SCENE_DOCUMENT_MAGIC_3 ||
        (format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V2 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V3 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V4 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V5 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V6 &&
             format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V7 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V8 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V9 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V10 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V11 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V12 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V13 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V14 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V15 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V16 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V17 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V18 &&
            format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V19 &&
            format_version != HENKA_SCENE_DOCUMENT_SPRITE2D_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_TILEMAP2D_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_TILESET2D_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_PLAYER2D_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_CAMERA_PRESENTATION2D_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_PARTICLE2D_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_PASSIVE_ANIMATION2D_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_PHYSICS2D_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_NATIVE_METADATA_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_EXTENDED_LIGHT_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_PRECIPITATION_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_INTERACTION_PROXY_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_ORIENTED_BOX_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_HINGED_DOOR_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_DESCRIPTOR_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_NATIVE_TRIANGLE_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_MATERIAL_TRIANGLE_FORMAT_VERSION &&
            format_version != HENKA_SCENE_DOCUMENT_FORMAT_VERSION) ||
        henka_scene_document_read_u32(data + 8U) != HENKA_SCENE_DOCUMENT_HEADER_BYTES ||
        henka_scene_document_read_u32(data + 36U) != 0U)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    payload_size = henka_scene_document_read_u64(data + 12U);
    object_count = henka_scene_document_read_u32(data + 20U);
    next_id = henka_scene_document_read_u64(data + 24U);
    checksum = henka_scene_document_read_u32(data + 32U);
    if (payload_size > HENKA_SCENE_DOCUMENT_MAX_FILE_BYTES - HENKA_SCENE_DOCUMENT_HEADER_BYTES ||
        payload_size != (uint64_t)(size - HENKA_SCENE_DOCUMENT_HEADER_BYTES) ||
        (uint64_t)object_count > payload_size/sizeof(uint64_t) ||
        checksum != henka_scene_document_checksum(data + HENKA_SCENE_DOCUMENT_HEADER_BYTES, (size_t)payload_size))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    candidate = (henka_scene_document_storage*)henka_calloc(1U, sizeof(*candidate));
    if (candidate == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto load_cleanup;
    }
    candidate->next_id = next_id;
    memcpy(
        candidate->scene_name,
        HENKA_SCENE_DOCUMENT_DEFAULT_NAME,
        sizeof(HENKA_SCENE_DOCUMENT_DEFAULT_NAME));
    candidate->audio_listener = henka_audio_listener_default();
    candidate->environment = henka_scene_document_environment_default();
    candidate->render_settings = henka_scene_render_settings_default();
    candidate->render_resources = henka_scene_render_resources_default();
    reader = (henka_scene_document_reader){
        data + HENKA_SCENE_DOCUMENT_HEADER_BYTES,
        (size_t)payload_size,
        0U,
        false};
    for (index = 0U; index < (size_t)object_count; ++index)
    {
        /* Reserve at most the next decoded record, never the header's
         * object count. Decode directly into the isolated candidate to
         * avoid a large object-sized stack copy on worker threads. */
        result=henka_scene_document_reserve_objects(candidate,candidate->object_count+1U);
        if(result!=HENKA_SUCCESS)goto load_cleanup;
        if (!henka_scene_document_decode_object(&reader,&candidate->objects[index],format_version))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto load_cleanup;
        }
        ++candidate->object_count;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V4 &&
        (!henka_scene_document_reader_float(
            &reader, &candidate->audio_listener.position.x) ||
            !henka_scene_document_reader_float(
                &reader, &candidate->audio_listener.position.y) ||
            !henka_scene_document_reader_float(
                &reader, &candidate->audio_listener.position.z) ||
            !henka_scene_document_reader_float(
                &reader, &candidate->audio_listener.forward.x) ||
            !henka_scene_document_reader_float(
                &reader, &candidate->audio_listener.forward.y) ||
            !henka_scene_document_reader_float(
                &reader, &candidate->audio_listener.forward.z) ||
            !henka_scene_document_reader_float(
                &reader, &candidate->audio_listener.up.x) ||
            !henka_scene_document_reader_float(
                &reader, &candidate->audio_listener.up.y) ||
            !henka_scene_document_reader_float(
                &reader, &candidate->audio_listener.up.z)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V7)
    {
        uint32_t has_camera;
        if (!henka_scene_document_reader_u32(&reader, &has_camera) || has_camera > 1U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto load_cleanup;
        }
        if (has_camera != 0U)
        {
            uint32_t projection_mode;
            candidate->has_camera = true;
            if (!henka_scene_document_reader_float(&reader, &candidate->camera.position.x) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.position.y) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.position.z) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.yaw_radians) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.pitch_radians) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.roll_radians) ||
                !henka_scene_document_reader_u32(&reader, &projection_mode) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.field_of_view_radians) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.orthographic_height) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.near_plane) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.far_plane) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.aspect_ratio) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.movement_speed) ||
                !henka_scene_document_reader_float(&reader, &candidate->camera.fast_movement_multiplier))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto load_cleanup;
            }
            candidate->camera.projection_mode = (henka_camera_projection_mode)projection_mode;
        }
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V10 &&
        !henka_scene_document_decode_environment(&reader, &candidate->environment))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V11 &&
        !henka_scene_document_decode_render_settings(
            &reader,
            &candidate->render_settings))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V12 &&
        !henka_scene_document_decode_render_resources(
            &reader,
            &candidate->render_resources))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V18 &&
        !henka_scene_document_decode_weather(&reader, &candidate->environment))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V19 &&
        (!henka_scene_document_reader_float(&reader, &candidate->environment.moon_dark_fraction) ||
         !henka_scene_document_validate_environment_value(&candidate->environment)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    if (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V17 &&
        !henka_scene_document_reader_string(
            &reader,
            candidate->scene_name,
            sizeof(candidate->scene_name)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    if(format_version>=HENKA_SCENE_DOCUMENT_EXTENDED_LIGHT_FORMAT_VERSION){
        uint32_t count=0;
        const bool weather=format_version>=HENKA_SCENE_DOCUMENT_PRECIPITATION_FORMAT_VERSION;
        const size_t record_bytes=(1U+HENKA_SCENE_DOCUMENT_LIGHT_VALUE_COUNT)*sizeof(uint32_t);
        const size_t weather_bytes=weather?HENKA_SCENE_DOCUMENT_PRECIPITATION_WIRE_BYTES:0U;
        const bool cutoff=format_version>=HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_FORMAT_VERSION;
        const size_t trailing_minimum=weather_bytes+(cutoff?sizeof(uint32_t):0U);
        if(!henka_scene_document_reader_u32(&reader,&count) || (!weather && !count) ||
            reader.size-reader.position<trailing_minimum ||
            count>(reader.size-reader.position-trailing_minimum)/record_bytes ||
            (!cutoff && (size_t)count*record_bytes!=reader.size-reader.position-weather_bytes)){
            result=HENKA_ERROR_INVALID_ARGUMENT;goto load_cleanup;
        }
        if(count)
        {
            candidate->extended_lights.entries=henka_calloc(count,sizeof(*candidate->extended_lights.entries));
            if(!candidate->extended_lights.entries){result=HENKA_ERROR_OUT_OF_MEMORY;goto load_cleanup;}
            candidate->extended_lights.count=count;
            candidate->extended_lights.capacity=count;
        }
        for(size_t i=0;i<count;++i){
            bool active=false;
            henka_scene_light_entry* entry=&candidate->extended_lights.entries[i];
            if(!henka_scene_document_reader_u32(&reader,&entry->index) ||
                !henka_scene_document_decode_light(&reader,&entry->light,&active)||!active){
                result=HENKA_ERROR_INVALID_ARGUMENT;goto load_cleanup;
            }
        }
        if(weather)
        {
            henka_scene_precipitation_desc* p=&candidate->precipitation;
            float* fields[]={&p->rain,&p->snow,&p->wind.x,&p->wind.y,
                &p->rain_offset.x,&p->rain_offset.y,&p->rain_offset.z,
                &p->snow_offset.x,&p->snow_offset.y,&p->snow_offset.z,&p->storm_strength,&p->storm_phase};
            for(size_t i=0;i<sizeof(fields)/sizeof(fields[0]);++i)
                if(!henka_scene_document_reader_float(&reader,fields[i])){
                    result=HENKA_ERROR_INVALID_ARGUMENT;goto load_cleanup;
                }
        }
    }
    if(format_version>=HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_FORMAT_VERSION)
    {
        uint32_t count=0,previous=0;
        const size_t stride=HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_RECORD_BYTES;
        if(!henka_scene_document_reader_u32(&reader,&count) ||
            (!count && format_version==HENKA_SCENE_DOCUMENT_SPOT_CUTOFF_FORMAT_VERSION) ||
            (size_t)count> (reader.size-reader.position)/stride ||
            (format_version<HENKA_SCENE_DOCUMENT_WEATHER_BINDING_FORMAT_VERSION &&
                (size_t)count*stride!=reader.size-reader.position) ||
            henka_local_light_validate_extension(candidate->extended_lights.entries,
                candidate->extended_lights.count)!=HENKA_SUCCESS)
        {
            result=HENKA_ERROR_INVALID_ARGUMENT;goto load_cleanup;
        }
        for(uint32_t i=0;i<count;++i)
        {
            uint32_t id=0;
            henka_scene_spot_cutoff c={0};c.enabled=true;
            if(!henka_scene_document_reader_u32(&reader,&id) || (i&&id<=previous) ||
                !henka_scene_document_reader_float(&reader,&c.up.x) ||
                !henka_scene_document_reader_float(&reader,&c.up.y) ||
                !henka_scene_document_reader_float(&reader,&c.up.z) ||
                !henka_scene_document_reader_float(&reader,&c.fade_start_radians) ||
                !henka_scene_document_reader_float(&reader,&c.fade_end_radians))
            {
                result=HENKA_ERROR_INVALID_ARGUMENT;goto load_cleanup;
            }
            henka_scene_light_desc* light=NULL;
            if(id<HENKA_SCENE_MAX_LOCAL_LIGHTS)
            {
                if(candidate->render_resources.local_light_active[id])
                    light=&candidate->render_resources.local_lights[id];
            }
            else
            {
                const size_t pos=henka_local_light_find(&candidate->extended_lights,id);
                if(pos<candidate->extended_lights.count&&candidate->extended_lights.entries[pos].index==id)
                    light=&candidate->extended_lights.entries[pos].light;
            }
            if(!light){result=HENKA_ERROR_INVALID_ARGUMENT;goto load_cleanup;}
            light->upper_cutoff=c;
            henka_scene_light_desc validated=*light;
            if(henka_scene_validate_light(&validated)!=HENKA_SUCCESS)
            {
                result=HENKA_ERROR_INVALID_ARGUMENT;goto load_cleanup;
            }
            previous=id;
        }
    }
    if(format_version>=HENKA_SCENE_DOCUMENT_WEATHER_BINDING_FORMAT_VERSION)
    {
        const size_t before=reader.position;
        if(!henka_scene_document_reader_string(&reader,candidate->weather_binding.relative_path,
                sizeof(candidate->weather_binding.relative_path))||
            !candidate->weather_binding.relative_path[0]||
            reader.position-before!=sizeof(uint16_t)+strlen(candidate->weather_binding.relative_path)||
            !henka_scene_document_reader_u64(&reader,&candidate->weather_binding.initial_tick))
        {
            result=HENKA_ERROR_INVALID_ARGUMENT;goto load_cleanup;
        }
    }
    if (reader.failed || reader.position != reader.size ||
        (format_version>=HENKA_SCENE_DOCUMENT_INTERACTION_PROXY_FORMAT_VERSION &&
         henka_scene_document_writer_version(candidate)!=format_version) ||
        henka_scene_document_validate_storage(candidate) != HENKA_SUCCESS)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto load_cleanup;
    }
    result=weather_binding_verify(candidate,project_root,NULL);
    if(result!=HENKA_SUCCESS) goto load_cleanup;
    {
        henka_scene_document_storage* previous = document->storage;
        document->storage = candidate;
        candidate = previous;
    }
    result = HENKA_SUCCESS;

load_cleanup:
    henka_scene_document_retire_storage(candidate);
    henka_free(data);
    return result;
}

static bool henka_scene_document_inspection_append(
    char* buffer,
    size_t capacity,
    size_t* inout_size,
    const char* format,
    ...)
{
    char line[256];
    va_list arguments;
    int written;
    if (buffer == NULL || inout_size == NULL || format == NULL || *inout_size >= capacity)
    {
        return false;
    }
    va_start(arguments, format);
    written = vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    if (written < 0 || (size_t)written >= sizeof(line) ||
        (size_t)written > capacity - *inout_size - 1U)
    {
        return false;
    }
    memcpy(buffer + *inout_size, line, (size_t)written);
    *inout_size += (size_t)written;
    buffer[*inout_size] = '\0';
    return true;
}

henka_result henka_scene_document_format_inspection(
    const henka_scene_document* document,
    char* buffer,
    size_t buffer_capacity,
    size_t* out_size)
{
    size_t size = 0U;
    size_t index;
    if (document == NULL || buffer == NULL || buffer_capacity == 0U || out_size == NULL ||
        henka_scene_document_validate(document) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    buffer[0] = '\0';
    if (!henka_scene_document_inspection_append(
            buffer,
            buffer_capacity,
            &size,
            "HSCN version=%u name=%s objects=%zu next_id=%llu\n",
            (unsigned int)henka_scene_document_writer_version(document->storage),
            document->storage->scene_name,
            document->storage->object_count,
            (unsigned long long)document->storage->next_id))
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < document->storage->object_count; ++index)
    {
        const henka_scene_document_object* object = &document->storage->objects[index];
        if (!henka_scene_document_inspection_append(
                buffer,
                buffer_capacity,
                &size,
                "object id=%llu source=%u renderer=%u interaction=%u physics=%u behaviors=%zu\n",
                (unsigned long long)object->id,
                (unsigned int)object->source.kind,
                object->renderer.enabled ? 1U : 0U,
                object->interaction.enabled ? 1U : 0U,
                object->physics.enabled ? 1U : 0U,
                object->behavior_count))
        {
            return HENKA_ERROR_LIMIT;
        }
        if (object->tilemap2d.enabled &&
            !henka_scene_document_inspection_append(buffer,buffer_capacity,&size,
                "tilemap2d id=%llu layer=%d order=%d\n",
                (unsigned long long)object->id,(int)object->tilemap2d.layer,(int)object->tilemap2d.order))
            return HENKA_ERROR_LIMIT;
    }
    *out_size = size;
    return HENKA_SUCCESS;
}

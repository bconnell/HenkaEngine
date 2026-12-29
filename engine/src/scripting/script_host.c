#include <henka/script.h>
#include "script_host_internal.h"
#include "script_state_internal.h"

#include <math.h>
#include <string.h>

#include <henka/memory.h>

typedef struct henka_script_binding
{
    uint32_t api_id;
    const henka_script_api_function* function;
} henka_script_binding;

struct henka_script_host
{
    size_t binding_count;
    henka_script_binding bindings[HENKA_SCRIPT_HOST_MAX_BINDINGS];
    henka_script_host_dispatch_callback dispatcher;
    void* dispatcher_user_data;
    bool dispatching;
    henka_script_state_store* state_store;
    henka_script_state_store* dialogue_original_state;
    henka_script_state_store* project_store;
    henka_script_state_store* dialogue_original_project;
    henka_script_project_state_grant* project_grants;
    size_t project_grant_count;
    bool project_callback,project_write_phase,project_access_failed;
    bool dialogue_state_failed;
    henka_script_state_identity state_identity;
    bool state_context_active;
    size_t event_head;
    size_t event_count;
    henka_script_event events[HENKA_SCRIPT_HOST_MAX_EVENTS];
};

static const henka_script_api_function g_schema[] =
{
    {
        HENKA_SCRIPT_API_ENTITY_IS_VALID,
        "Entity.IsValid",
        HENKA_SCRIPT_API_DOMAIN_ENTITY,
        HENKA_SCRIPT_API_VALUE_BOOL,
        1U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_TRANSFORM_GET_POSITION,
        "Transform.GetPosition",
        HENKA_SCRIPT_API_DOMAIN_TRANSFORM,
        HENKA_SCRIPT_API_VALUE_VEC3,
        1U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_TRANSFORM_SET_POSITION,
        "Transform.SetPosition",
        HENKA_SCRIPT_API_DOMAIN_TRANSFORM,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VEC3,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_INPUT_IS_ACTION_DOWN,
        "Input.IsActionDown",
        HENKA_SCRIPT_API_DOMAIN_INPUT,
        HENKA_SCRIPT_API_VALUE_BOOL,
        1U,
        {HENKA_SCRIPT_API_VALUE_ACTION_ID, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_PHYSICS_APPLY_IMPULSE,
        "Physics.ApplyImpulse",
        HENKA_SCRIPT_API_DOMAIN_PHYSICS,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VEC3,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_INTERACTION_TRY,
        "Interaction.Try",
        HENKA_SCRIPT_API_DOMAIN_INTERACTION,
        HENKA_SCRIPT_API_VALUE_RESULT,
        1U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_EVENTS_EMIT,
        "Events.Emit",
        HENKA_SCRIPT_API_DOMAIN_EVENTS,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_EVENT_ID, HENKA_SCRIPT_API_VALUE_ENTITY,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_STATE_GET_I32,
        "State.GetI32",
        HENKA_SCRIPT_API_DOMAIN_STATE,
        HENKA_SCRIPT_API_VALUE_I32,
        1U,
        {HENKA_SCRIPT_API_VALUE_STATE_KEY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_STATE_SET_I32,
        "State.SetI32",
        HENKA_SCRIPT_API_DOMAIN_STATE,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_STATE_KEY, HENKA_SCRIPT_API_VALUE_I32,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_STATE_GET_BOOL,
        "State.GetBool",
        HENKA_SCRIPT_API_DOMAIN_STATE,
        HENKA_SCRIPT_API_VALUE_BOOL,
        1U,
        {HENKA_SCRIPT_API_VALUE_STATE_KEY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_STATE_SET_BOOL,
        "State.SetBool",
        HENKA_SCRIPT_API_DOMAIN_STATE,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_STATE_KEY, HENKA_SCRIPT_API_VALUE_BOOL,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_STOP,
        "Audio.Stop",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        1U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_RESTART,
        "Audio.Restart",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        1U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_IS_PLAYING,
        "Audio.IsPlaying",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_BOOL,
        1U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_PLAY,
        "Audio.Play",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        1U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_PAUSE,
        "Audio.Pause",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        1U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_RESUME,
        "Audio.Resume",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        1U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_VOID,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_SET_GAIN,
        "Audio.SetGain",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_FLOAT32,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_SET_PITCH,
        "Audio.SetPitch",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_FLOAT32,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_SET_LOOPING,
        "Audio.SetLooping",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_BOOL,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_SET_SPATIAL,
        "Audio.SetSpatial",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_BOOL,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_SET_BUS,
        "Audio.SetBus",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_I32,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {
        HENKA_SCRIPT_API_AUDIO_SEEK,
        "Audio.Seek",
        HENKA_SCRIPT_API_DOMAIN_AUDIO,
        HENKA_SCRIPT_API_VALUE_RESULT,
        2U,
        {HENKA_SCRIPT_API_VALUE_ENTITY, HENKA_SCRIPT_API_VALUE_I32,
         HENKA_SCRIPT_API_VALUE_VOID, HENKA_SCRIPT_API_VALUE_VOID}
    },
    {HENKA_SCRIPT_API_PROJECT_STATE_GET_I32,"ProjectState.GetI32",HENKA_SCRIPT_API_DOMAIN_STATE,
        HENKA_SCRIPT_API_VALUE_I32,1U,{HENKA_SCRIPT_API_VALUE_STATE_KEY}},
    {HENKA_SCRIPT_API_PROJECT_STATE_SET_I32,"ProjectState.SetI32",HENKA_SCRIPT_API_DOMAIN_STATE,
        HENKA_SCRIPT_API_VALUE_RESULT,2U,{HENKA_SCRIPT_API_VALUE_STATE_KEY,HENKA_SCRIPT_API_VALUE_I32}},
    {HENKA_SCRIPT_API_PROJECT_STATE_GET_BOOL,"ProjectState.GetBool",HENKA_SCRIPT_API_DOMAIN_STATE,
        HENKA_SCRIPT_API_VALUE_BOOL,1U,{HENKA_SCRIPT_API_VALUE_STATE_KEY}},
    {HENKA_SCRIPT_API_PROJECT_STATE_SET_BOOL,"ProjectState.SetBool",HENKA_SCRIPT_API_DOMAIN_STATE,
        HENKA_SCRIPT_API_VALUE_RESULT,2U,{HENKA_SCRIPT_API_VALUE_STATE_KEY,HENKA_SCRIPT_API_VALUE_BOOL}}
};

static const size_t g_schema_count = sizeof(g_schema) / sizeof(g_schema[0]);

static bool henka_script_schema_is_valid(void)
{
    size_t index;
    for (index = 0U; index < g_schema_count; ++index)
    {
        size_t compare_index;
        if (g_schema[index].id == 0U ||
            g_schema[index].name == NULL ||
            g_schema[index].parameter_count > HENKA_SCRIPT_API_MAX_PARAMETERS)
        {
            return false;
        }
        for (compare_index = index + 1U; compare_index < g_schema_count; ++compare_index)
        {
            if (g_schema[index].id == g_schema[compare_index].id ||
                strcmp(g_schema[index].name, g_schema[compare_index].name) == 0)
            {
                return false;
            }
        }
    }
    return true;
}

henka_result henka_script_api_schema_get(
    const henka_script_api_function** out_functions,
    size_t* out_count)
{
    if (out_functions == NULL || out_count == NULL || !henka_script_schema_is_valid())
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_functions = g_schema;
    *out_count = g_schema_count;
    return HENKA_SUCCESS;
}

henka_result henka_script_api_schema_find_by_id(
    uint32_t id,
    const henka_script_api_function** out_function)
{
    size_t index;
    if (out_function == NULL || id == 0U || !henka_script_schema_is_valid())
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_function = NULL;
    for (index = 0U; index < g_schema_count; ++index)
    {
        if (g_schema[index].id == id)
        {
            *out_function = &g_schema[index];
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_script_api_schema_find_by_name(
    const char* name,
    const henka_script_api_function** out_function)
{
    size_t index;
    if (name == NULL || name[0] == '\0' || out_function == NULL ||
        !henka_script_schema_is_valid())
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_function = NULL;
    for (index = 0U; index < g_schema_count; ++index)
    {
        if (strcmp(g_schema[index].name, name) == 0)
        {
            *out_function = &g_schema[index];
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_script_host_create(henka_script_host** out_host)
{
    henka_script_host* host;
    const henka_script_api_function* functions;
    size_t count;
    if (out_host == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_host = NULL;
    if (henka_script_api_schema_get(&functions, &count) != HENKA_SUCCESS ||
        count > HENKA_SCRIPT_HOST_MAX_BINDINGS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    host = (henka_script_host*)henka_calloc(1U, sizeof(*host));
    if (host == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    *out_host = host;
    return HENKA_SUCCESS;
}

void henka_script_host_destroy(henka_script_host* host)
{
    if (host && host->dialogue_original_state) henka_script_state_store_destroy(host->state_store);
    if (host && host->dialogue_original_project) henka_script_state_store_destroy(host->project_store);
    if (host) henka_free(host->project_grants);
    henka_free(host);
}

henka_result henka_script_host_bind_api(
    henka_script_host* host,
    uint32_t api_id,
    size_t* out_binding_index)
{
    const henka_script_api_function* function;
    size_t index;
    if (host && host->dialogue_original_state)
    {
        host->dialogue_state_failed=true;
        return HENKA_ERROR_INVALID_STATE;
    }
    if (host == NULL || out_binding_index == NULL ||
        henka_script_api_schema_find_by_id(api_id, &function) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < host->binding_count; ++index)
    {
        if (host->bindings[index].api_id == api_id)
        {
            *out_binding_index = index;
            return HENKA_SUCCESS;
        }
    }
    if (host->binding_count >= HENKA_SCRIPT_HOST_MAX_BINDINGS)
    {
        return HENKA_ERROR_LIMIT;
    }
    index = host->binding_count++;
    host->bindings[index].api_id = api_id;
    host->bindings[index].function = function;
    *out_binding_index = index;
    return HENKA_SUCCESS;
}

henka_result henka_script_host_get_binding(
    const henka_script_host* host,
    size_t binding_index,
    const henka_script_api_function** out_function)
{
    if (host == NULL || out_function == NULL ||
        binding_index >= host->binding_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_function = host->bindings[binding_index].function;
    return HENKA_SUCCESS;
}

size_t henka_script_host_get_binding_count(const henka_script_host* host)
{
    return host == NULL ? 0U : host->binding_count;
}

static bool project_identity_equal(henka_script_state_identity a,henka_script_state_identity b)
{
    return a.entity_id==b.entity_id && a.behavior_id==b.behavior_id;
}

henka_result henka_script_project_state_validate_grants(const henka_script_project_state_grant* grants,size_t count)
{
    if ((count && !grants) || count>SIZE_MAX/sizeof(*grants)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<count;++i)
    {
        const henka_script_project_state_grant* g=&grants[i];
        if (!g->requester.entity_id || !g->requester.behavior_id || !g->project.entity_id ||
            !g->project.behavior_id || !g->requester_key || !g->project_key ||
            (g->type!=HENKA_SCRIPT_STATE_VALUE_I32 && g->type!=HENKA_SCRIPT_STATE_VALUE_BOOL))
            return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0U;j<i;++j)
        {
            const henka_script_project_state_grant* previous=&grants[j];
            if ((project_identity_equal(g->requester,previous->requester) &&
                 g->requester_key==previous->requester_key) ||
                (project_identity_equal(g->project,previous->project) &&
                 g->project_key==previous->project_key && g->type!=previous->type))
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_script_host_set_project_state(henka_script_host* host,henka_script_state_store* store,
    const henka_script_project_state_grant* grants,size_t count)
{
    if (!host || host->dispatching || host->state_context_active || host->dialogue_original_state ||
        host->project_callback || (count && !store) || (store && store==host->state_store))
        return HENKA_ERROR_INVALID_STATE;
    henka_result result=henka_script_project_state_validate_grants(grants,count);
    if (result!=HENKA_SUCCESS) return result;
    henka_script_project_state_grant* copy=NULL;
    if (count)
    {
        copy=henka_malloc(count*sizeof(*copy));
        if (!copy) return HENKA_ERROR_OUT_OF_MEMORY;
        memcpy(copy,grants,count*sizeof(*copy));
    }
    henka_free(host->project_grants);host->project_grants=copy;
    host->project_grant_count=count;host->project_store=store;
    return HENKA_SUCCESS;
}

bool henka_script_host_entity_has_project_write(const henka_script_host* host,uint64_t entity_id)
{
    if (!host || !host->project_store) return false;
    for (size_t i=0U;i<host->project_grant_count;++i)
        if (host->project_grants[i].requester.entity_id==entity_id && host->project_grants[i].write)
            return true;
    return false;
}

void henka_script_host_begin_project_callback(henka_script_host* host,bool lua,bool writable)
{
    if (!host) return;
    host->project_callback=lua;
    host->project_write_phase=lua && writable;
    host->project_access_failed=false;
}

henka_result henka_script_host_end_project_callback(henka_script_host* host)
{
    if (!host) return HENKA_ERROR_INVALID_ARGUMENT;
    const bool failed=host->project_access_failed;
    host->project_callback=host->project_write_phase=host->project_access_failed=false;
    return failed ? HENKA_ERROR_INVALID_STATE : HENKA_SUCCESS;
}

bool henka_script_host_preflight_lua_api(henka_script_host* host,bool state_api)
{
    if (host && host->dialogue_original_state && !state_api)
    {
        host->dialogue_state_failed=true;
        return false;
    }
    return true;
}
void henka_script_host_lua_api_failed(henka_script_host* host,bool project_api)
{
    if (!host) return;
    if (host->dialogue_original_state) host->dialogue_state_failed=true;
    if (project_api) host->project_access_failed=true;
}

const henka_script_project_state_grant* henka_script_project_state_find_grant(
    const henka_script_project_state_grant* grants,size_t count,
    henka_script_state_identity requester,uint32_t requester_key)
{
    if(!grants || !requester.entity_id || !requester.behavior_id || !requester_key) return NULL;
    for(size_t i=0U;i<count;++i)
        if(project_identity_equal(grants[i].requester,requester) && grants[i].requester_key==requester_key)
            return &grants[i];
    return NULL;
}
henka_result henka_script_project_state_read_grant(const henka_script_state_store* store,
    const henka_script_project_state_grant* grant,henka_script_state_value_type expected,
    henka_script_state_value* out_value,bool* present)
{
    if(!out_value || !present)return HENKA_ERROR_INVALID_ARGUMENT;
    *out_value=(henka_script_state_value){0};*present=false;
    if(!store || !grant || grant->type!=expected ||
        (expected!=HENKA_SCRIPT_STATE_VALUE_BOOL && expected!=HENKA_SCRIPT_STATE_VALUE_I32))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_script_state_store_get(store,grant->project,grant->project_key,out_value,present);
    if(result!=HENKA_SUCCESS || (*present && out_value->type!=expected))
    {
        *out_value=(henka_script_state_value){0};*present=false;
        return result==HENKA_SUCCESS?HENKA_ERROR_INVALID_STATE:result;
    }
    return HENKA_SUCCESS;
}
static const henka_script_project_state_grant* automatic_grant(const henka_script_host* host,
    henka_script_state_identity requester,uint32_t key)
{
    return henka_script_project_state_find_grant(host->project_grants,host->project_grant_count,requester,key);
}
static bool automatic_grant_same(const henka_script_project_state_grant* a,
    const henka_script_project_state_grant* b)
{
    return project_identity_equal(a->project,b->project) && a->project_key==b->project_key;
}
static henka_result automatic_bool(const henka_script_state_store* store,
    const henka_script_project_state_grant* grant,bool* value)
{
    henka_script_state_value actual={0};bool present=false;
    henka_result result=henka_script_project_state_read_grant(store,grant,HENKA_SCRIPT_STATE_VALUE_BOOL,&actual,&present);
    *value=result==HENKA_SUCCESS && present && actual.as.boolean;
    return result;
}
henka_result henka_script_host_automatic_dialogue_claim(henka_script_host* host,
    const henka_automatic_dialogue_trigger* trigger,bool claim,bool* eligible)
{
    if (!eligible) return HENKA_ERROR_INVALID_ARGUMENT;
    *eligible=false;
    if (!host || !trigger || !host->project_store ||
        (trigger->condition_count && (!trigger->condition_keys || !trigger->threshold)) ||
        (!trigger->condition_count && (trigger->threshold || !trigger->after_nanoseconds)) ||
        trigger->threshold>trigger->condition_count ||
        (trigger->after_nanoseconds && (!trigger->clock_identity.entity_id ||
         !trigger->clock_identity.behavior_id || !trigger->clock_key)) ||
        (!trigger->after_nanoseconds && (trigger->clock_identity.entity_id ||
         trigger->clock_identity.behavior_id || trigger->clock_key)) ||
        !trigger->requester.entity_id || !trigger->requester.behavior_id || !trigger->once_key ||
        (claim && (!host->dialogue_original_state || !host->dialogue_original_project)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_script_project_state_grant* once=automatic_grant(host,trigger->requester,trigger->once_key);
    if (!once || once->type!=HENKA_SCRIPT_STATE_VALUE_BOOL || once->write) return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0U;i<host->project_grant_count;++i)
        if (&host->project_grants[i]!=once && automatic_grant_same(once,&host->project_grants[i]))
            return HENKA_ERROR_INVALID_ARGUMENT;
    bool claimed=false,time_ready=true;
    henka_result result=automatic_bool(host->project_store,once,&claimed);
    if(result==HENKA_SUCCESS && trigger->after_nanoseconds)
    {
        for(size_t i=0U;i<host->project_grant_count;++i)
            if(project_identity_equal(host->project_grants[i].project,trigger->clock_identity) &&
                host->project_grants[i].project_key==trigger->clock_key)return HENKA_ERROR_INVALID_ARGUMENT;
        uint64_t actual=0U;bool present=false;
        result=henka_script_state_store_get_host_time_ns(host->project_store,trigger->clock_identity,
            trigger->clock_key,&actual,&present);
        if(result==HENKA_SUCCESS && !present)result=HENKA_ERROR_INVALID_STATE;
        time_ready=result==HENKA_SUCCESS && actual>=trigger->after_nanoseconds;
    }
    size_t matched=0U;
    for(size_t i=0U;result==HENKA_SUCCESS && i<trigger->condition_count;++i)
    {
        const henka_script_project_state_grant* condition=automatic_grant(host,trigger->requester,trigger->condition_keys[i]);
        if (!condition || condition->type!=HENKA_SCRIPT_STATE_VALUE_BOOL || automatic_grant_same(once,condition))
            return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t j=0U;j<i;++j)
            if(automatic_grant_same(condition,automatic_grant(host,trigger->requester,trigger->condition_keys[j])))
                return HENKA_ERROR_INVALID_ARGUMENT;
        bool value=false;
        result=automatic_bool(host->project_store,condition,&value);
        if(value) ++matched;
    }
    if(result!=HENKA_SUCCESS || claimed || !time_ready || matched<trigger->threshold) return result;
    if(claim) result=henka_script_state_store_set(host->project_store,once->project,once->project_key,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}});
    *eligible=result==HENKA_SUCCESS;
    return result;
}

henka_result henka_script_host_begin_dialogue_state(henka_script_host* host)
{
    if (!host || host->dispatching || host->state_context_active ||
        !host->state_store || host->dialogue_original_state) return HENKA_ERROR_INVALID_STATE;
    henka_script_state_store *candidate=NULL,*project_candidate=NULL;
    henka_result result=henka_script_state_store_clone(host->state_store,&candidate);
    if (result==HENKA_SUCCESS && host->project_store)
        result=henka_script_state_store_clone(host->project_store,&project_candidate);
    if (result==HENKA_SUCCESS)
    {
        host->dialogue_original_state=host->state_store;
        host->state_store=candidate;
        if (project_candidate)
        {
            host->dialogue_original_project=host->project_store;
            host->project_store=project_candidate;
        }
        host->dialogue_state_failed=false;
    }
    else
    {
        henka_script_state_store_destroy(candidate);
        henka_script_state_store_destroy(project_candidate);
    }
    return result;
}

henka_result henka_script_host_end_dialogue_state(henka_script_host* host,bool commit)
{
    if (!host || host->dispatching || !host->dialogue_original_state)
        return HENKA_ERROR_INVALID_STATE;
    henka_script_state_store* candidate=host->state_store;
    henka_script_state_store* original=host->dialogue_original_state;
    const bool failed=host->dialogue_state_failed || host->state_context_active;
    host->state_store=original;
    host->dialogue_original_state=NULL;
    host->dialogue_state_failed=false;
    host->state_context_active=false;
    host->state_identity=(henka_script_state_identity){0U,0U};
    henka_script_state_store* project_candidate=host->dialogue_original_project?host->project_store:NULL;
    henka_script_state_store* project_original=host->dialogue_original_project;
    if (project_original) host->project_store=project_original;
    host->dialogue_original_project=NULL;
    henka_result result=failed?HENKA_ERROR_INVALID_STATE:HENKA_SUCCESS;
    /* Both candidates were independently allocated by this transaction. The
     * bounded codec's copy commit has no allocation or other failure point
     * for those valid distinct stores. */
    if (commit && !failed)
    {
        result=henka_script_state_store_commit_candidate(original,candidate);
        if (result==HENKA_SUCCESS && project_original)
            result=henka_script_state_store_commit_candidate(project_original,project_candidate);
    }
    henka_script_state_store_destroy(candidate);
    henka_script_state_store_destroy(project_candidate);
    return result;
}

henka_result henka_script_host_set_state_store(
    henka_script_host* host,
    henka_script_state_store* store)
{
    if (host == NULL || host->dispatching || host->dialogue_original_state)
    {
        if (host && host->dialogue_original_state) host->dialogue_state_failed=true;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (store && store==host->project_store) return HENKA_ERROR_INVALID_ARGUMENT;
    host->state_store = store;
    return HENKA_SUCCESS;
}

henka_result henka_script_host_set_execution_context(
    henka_script_host* host,
    henka_script_state_identity identity)
{
    if (host == NULL || host->dispatching ||
        (identity.entity_id == 0U && identity.behavior_id != 0U))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    host->state_identity = identity;
    host->state_context_active = identity.entity_id != 0U &&
        identity.behavior_id != 0U;
    return HENKA_SUCCESS;
}

static bool henka_script_host_has_binding(
    const henka_script_host* host,
    uint32_t api_id)
{
    size_t index;
    if (host == NULL)
    {
        return false;
    }
    for (index = 0U; index < host->binding_count; ++index)
    {
        if (host->bindings[index].api_id == api_id)
        {
            return true;
        }
    }
    return false;
}

static bool henka_script_api_value_is_valid(
    const henka_script_api_value* value)
{
    if (value == NULL)
    {
        return false;
    }
    switch (value->type)
    {
        case HENKA_SCRIPT_API_VALUE_VOID:
        case HENKA_SCRIPT_API_VALUE_BOOL:
        case HENKA_SCRIPT_API_VALUE_I32:
        case HENKA_SCRIPT_API_VALUE_ENTITY:
        case HENKA_SCRIPT_API_VALUE_ACTION_ID:
        case HENKA_SCRIPT_API_VALUE_EVENT_ID:
        case HENKA_SCRIPT_API_VALUE_RESULT:
            return true;
        case HENKA_SCRIPT_API_VALUE_STATE_KEY:
            return value->as.state_key != 0U;
        case HENKA_SCRIPT_API_VALUE_FLOAT32:
            return isfinite(value->as.f32) != 0;
        case HENKA_SCRIPT_API_VALUE_VEC3:
            return isfinite(value->as.vec3.x) != 0 &&
                isfinite(value->as.vec3.y) != 0 &&
                isfinite(value->as.vec3.z) != 0;
        default:
            return false;
    }
}

static bool henka_script_host_is_state_api(uint32_t api_id)
{
    return api_id == HENKA_SCRIPT_API_STATE_GET_I32 ||
        api_id == HENKA_SCRIPT_API_STATE_SET_I32 ||
        api_id == HENKA_SCRIPT_API_STATE_GET_BOOL ||
        api_id == HENKA_SCRIPT_API_STATE_SET_BOOL ||
        (api_id>=HENKA_SCRIPT_API_PROJECT_STATE_GET_I32 && api_id<=HENKA_SCRIPT_API_PROJECT_STATE_SET_BOOL);
}

static bool project_state_api(uint32_t api_id)
{
    return api_id>=HENKA_SCRIPT_API_PROJECT_STATE_GET_I32 && api_id<=HENKA_SCRIPT_API_PROJECT_STATE_SET_BOOL;
}

static henka_result invoke_project_state(henka_script_host* host,uint32_t api_id,
    const henka_script_api_value* arguments,henka_script_api_value* out)
{
    if (!host->project_callback || !host->state_context_active || !host->project_store)
        return HENKA_ERROR_INVALID_STATE;
    const bool write=api_id==HENKA_SCRIPT_API_PROJECT_STATE_SET_I32 || api_id==HENKA_SCRIPT_API_PROJECT_STATE_SET_BOOL;
    const bool integer=api_id==HENKA_SCRIPT_API_PROJECT_STATE_GET_I32 || api_id==HENKA_SCRIPT_API_PROJECT_STATE_SET_I32;
    const henka_script_state_value_type type=integer?HENKA_SCRIPT_STATE_VALUE_I32:HENKA_SCRIPT_STATE_VALUE_BOOL;
    const henka_script_project_state_grant* grant=NULL;
    for (size_t i=0U;i<host->project_grant_count;++i)
        if (project_identity_equal(host->project_grants[i].requester,host->state_identity) &&
            host->project_grants[i].requester_key==arguments[0].as.state_key)
        { grant=&host->project_grants[i];break; }
    if (!grant || grant->type!=type || (write && (!grant->write || !host->project_write_phase ||
        !host->dialogue_original_state || !host->dialogue_original_project)))
        return HENKA_ERROR_INVALID_STATE;
    henka_script_state_value value={0};
    bool present=false;
    henka_result result=henka_script_state_store_get(host->project_store,grant->project,grant->project_key,&value,&present);
    if (result!=HENKA_SUCCESS) return result;
    if (present && value.type!=type) return HENKA_ERROR_INVALID_STATE;
    if (write)
    {
        value.type=type;
        if (integer) value.as.i32=arguments[1].as.i32;
        else value.as.boolean=arguments[1].as.boolean;
        result=henka_script_state_store_set(host->project_store,grant->project,grant->project_key,value);
        out->type=HENKA_SCRIPT_API_VALUE_RESULT;out->as.result=result;out->present=true;
    }
    else
    {
        out->type=integer?HENKA_SCRIPT_API_VALUE_I32:HENKA_SCRIPT_API_VALUE_BOOL;
        if (integer) out->as.i32=present?value.as.i32:0;
        else out->as.boolean=present&&value.as.boolean;
        out->present=present;
    }
    return result;
}

static henka_result henka_script_host_invoke_state(
    henka_script_host* host,
    uint32_t api_id,
    const henka_script_api_value* arguments,
    henka_script_api_value* out_value)
{
    henka_script_state_value state_value;
    bool present = false;
    henka_result result;
    if (host == NULL || arguments == NULL || out_value == NULL ||
        host->state_store == NULL || !host->state_context_active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (api_id == HENKA_SCRIPT_API_STATE_GET_I32 ||
        api_id == HENKA_SCRIPT_API_STATE_GET_BOOL)
    {
        result = henka_script_state_store_get(
            host->state_store,
            host->state_identity,
            arguments[0].as.state_key,
            &state_value,
            &present);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        if (api_id == HENKA_SCRIPT_API_STATE_GET_I32)
        {
            out_value->type = HENKA_SCRIPT_API_VALUE_I32;
            out_value->as.i32 = present &&
                state_value.type == HENKA_SCRIPT_STATE_VALUE_I32
                ? state_value.as.i32
                : 0;
        }
        else
        {
            out_value->type = HENKA_SCRIPT_API_VALUE_BOOL;
            out_value->as.boolean = present &&
                state_value.type == HENKA_SCRIPT_STATE_VALUE_BOOL &&
                state_value.as.boolean;
        }
        out_value->present = present;
        return HENKA_SUCCESS;
    }
    if (api_id == HENKA_SCRIPT_API_STATE_SET_I32)
    {
        state_value = (henka_script_state_value){
            HENKA_SCRIPT_STATE_VALUE_I32,
            {.i32 = arguments[1].as.i32}};
    }
    else if (api_id == HENKA_SCRIPT_API_STATE_SET_BOOL)
    {
        state_value = (henka_script_state_value){
            HENKA_SCRIPT_STATE_VALUE_BOOL,
            {.boolean = arguments[1].as.boolean}};
    }
    else
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_script_state_store_set(
        host->state_store,
        host->state_identity,
        arguments[0].as.state_key,
        state_value);
    out_value->type = HENKA_SCRIPT_API_VALUE_RESULT;
    out_value->as.result = result;
    out_value->present = true;
    return HENKA_SUCCESS;
}

henka_result henka_script_host_set_dispatcher(
    henka_script_host* host,
    henka_script_host_dispatch_callback callback,
    void* user_data)
{
    if (host == NULL || host->dispatching || host->dialogue_original_state)
    {
        if (host && host->dialogue_original_state) host->dialogue_state_failed=true;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    host->dispatcher = callback;
    host->dispatcher_user_data = user_data;
    return HENKA_SUCCESS;
}

henka_result henka_script_host_emit_event(
    henka_script_host* host,
    uint32_t event_id,
    uint64_t source_entity,
    uint64_t frame_index)
{
    const size_t tail = host == NULL
        ? 0U
        : (host->event_head + host->event_count) % HENKA_SCRIPT_HOST_MAX_EVENTS;
    if (host && host->dialogue_original_state)
    {
        host->dialogue_state_failed=true;
        return HENKA_ERROR_INVALID_STATE;
    }
    if (host == NULL || event_id == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (host->event_count >= HENKA_SCRIPT_HOST_MAX_EVENTS)
    {
        return HENKA_ERROR_LIMIT;
    }
    host->events[tail] = (henka_script_event){event_id, source_entity, frame_index};
    ++host->event_count;
    return HENKA_SUCCESS;
}

henka_result henka_script_host_poll_event(
    henka_script_host* host,
    henka_script_event* out_event)
{
    if (out_event != NULL)
    {
        *out_event = (henka_script_event){0U, 0U, 0U};
    }
    if (host && host->dialogue_original_state)
    {
        host->dialogue_state_failed=true;
        return HENKA_ERROR_INVALID_STATE;
    }
    if (host == NULL || out_event == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (host->event_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_event = host->events[host->event_head];
    host->events[host->event_head] = (henka_script_event){0U, 0U, 0U};
    host->event_head = (host->event_head + 1U) % HENKA_SCRIPT_HOST_MAX_EVENTS;
    --host->event_count;
    return HENKA_SUCCESS;
}

size_t henka_script_host_get_pending_event_count(
    const henka_script_host* host)
{
    return host == NULL ? 0U : host->event_count;
}

henka_result henka_script_host_invoke(
    henka_script_host* host,
    uint32_t api_id,
    const henka_script_api_value* arguments,
    size_t argument_count,
    henka_script_api_value* out_value)
{
    const henka_script_api_function* function = NULL;
    size_t index;
    henka_result result;
    if (out_value != NULL)
    {
        memset(out_value, 0, sizeof(*out_value));
        out_value->type = HENKA_SCRIPT_API_VALUE_VOID;
    }
    if (host && host->dialogue_original_state && !henka_script_host_is_state_api(api_id))
    {
        host->dialogue_state_failed=true;
        return HENKA_ERROR_INVALID_STATE;
    }
    if (host == NULL || host->dispatching ||
        henka_script_api_schema_find_by_id(api_id, &function) != HENKA_SUCCESS ||
        !henka_script_host_has_binding(host, api_id) ||
        argument_count != function->parameter_count ||
        (argument_count != 0U && arguments == NULL) ||
        (function->return_type != HENKA_SCRIPT_API_VALUE_VOID && out_value == NULL))
    {
        henka_script_host_lua_api_failed(host,project_state_api(api_id));
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < argument_count; ++index)
    {
        if (arguments[index].type != function->parameters[index] ||
            !henka_script_api_value_is_valid(&arguments[index]))
        {
            henka_script_host_lua_api_failed(host,project_state_api(api_id));
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    if (out_value != NULL)
    {
        out_value->type = function->return_type;
    }
    if (henka_script_host_is_state_api(api_id))
    {
        const bool project=project_state_api(api_id);
        result=project?invoke_project_state(host,api_id,arguments,out_value):
            henka_script_host_invoke_state(host,api_id,arguments,out_value);
        if (result!=HENKA_SUCCESS ||
            (out_value && out_value->type==HENKA_SCRIPT_API_VALUE_RESULT && out_value->as.result!=HENKA_SUCCESS))
            henka_script_host_lua_api_failed(host,project);
        return result;
    }
    if (api_id == HENKA_SCRIPT_API_EVENTS_EMIT && host->dispatcher == NULL)
    {
        result = henka_script_host_emit_event(
            host,
            arguments[0].as.event_id,
            arguments[1].as.entity,
            0U);
        if (out_value != NULL)
        {
            out_value->as.result = result;
        }
        return result;
    }
    if (host->dispatcher == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    host->dispatching = true;
    result = host->dispatcher(
        host->dispatcher_user_data,
        api_id,
        arguments,
        argument_count,
        out_value);
    host->dispatching = false;
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (function->return_type != HENKA_SCRIPT_API_VALUE_VOID &&
        (out_value == NULL || out_value->type != function->return_type))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

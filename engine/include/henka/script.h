#ifndef HENKA_SCRIPT_H
#define HENKA_SCRIPT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/math.h>
#include <henka/result.h>
#include <henka/script_state.h>

#define HENKA_SCRIPT_API_SCHEMA_VERSION UINT32_C(1)
#define HENKA_SCRIPT_API_MAX_PARAMETERS 4U
#define HENKA_SCRIPT_HOST_MAX_BINDINGS 128U
#define HENKA_SCRIPT_HOST_MAX_EVENTS 256U

typedef struct henka_script_host henka_script_host;

typedef enum henka_script_language
{
    HENKA_SCRIPT_LANGUAGE_NONE = 0,
    HENKA_SCRIPT_LANGUAGE_LUA,
    HENKA_SCRIPT_LANGUAGE_HENKASCRIPT
} henka_script_language;

typedef enum henka_script_api_domain
{
    HENKA_SCRIPT_API_DOMAIN_ENTITY = 0,
    HENKA_SCRIPT_API_DOMAIN_TRANSFORM,
    HENKA_SCRIPT_API_DOMAIN_INPUT,
    HENKA_SCRIPT_API_DOMAIN_PHYSICS,
    HENKA_SCRIPT_API_DOMAIN_INTERACTION,
    HENKA_SCRIPT_API_DOMAIN_EVENTS,
    HENKA_SCRIPT_API_DOMAIN_STATE,
    HENKA_SCRIPT_API_DOMAIN_AUDIO
} henka_script_api_domain;

typedef enum henka_script_api_value_type
{
    HENKA_SCRIPT_API_VALUE_VOID = 0,
    HENKA_SCRIPT_API_VALUE_BOOL,
    HENKA_SCRIPT_API_VALUE_I32,
    HENKA_SCRIPT_API_VALUE_FLOAT32,
    HENKA_SCRIPT_API_VALUE_VEC3,
    HENKA_SCRIPT_API_VALUE_ENTITY,
    HENKA_SCRIPT_API_VALUE_ACTION_ID,
    HENKA_SCRIPT_API_VALUE_EVENT_ID,
    HENKA_SCRIPT_API_VALUE_STATE_KEY,
    HENKA_SCRIPT_API_VALUE_RESULT,
    /* Lifecycle-only immutable dialogue record, not a host API argument. */
    HENKA_SCRIPT_API_VALUE_DIALOGUE_EVENT
} henka_script_api_value_type;

typedef struct henka_script_api_value
{
    henka_script_api_value_type type;
    union
    {
        bool boolean;
        int32_t i32;
        float f32;
        henka_vec3 vec3;
        uint64_t entity;
        uint32_t action_id;
        uint32_t event_id;
        uint32_t state_key;
        henka_result result;
    } as;
    bool present;
} henka_script_api_value;

typedef henka_result (*henka_script_host_dispatch_callback)(
    void* user_data,
    uint32_t api_id,
    const henka_script_api_value* arguments,
    size_t argument_count,
    henka_script_api_value* out_value);

typedef struct henka_script_event
{
    uint32_t event_id;
    uint64_t source_entity;
    uint64_t frame_index;
} henka_script_event;

typedef enum henka_script_api_id
{
    HENKA_SCRIPT_API_ENTITY_IS_VALID = UINT32_C(0x0101),
    HENKA_SCRIPT_API_TRANSFORM_GET_POSITION = UINT32_C(0x0201),
    HENKA_SCRIPT_API_TRANSFORM_SET_POSITION = UINT32_C(0x0202),
    HENKA_SCRIPT_API_INPUT_IS_ACTION_DOWN = UINT32_C(0x0301),
    HENKA_SCRIPT_API_PHYSICS_APPLY_IMPULSE = UINT32_C(0x0401),
    HENKA_SCRIPT_API_INTERACTION_TRY = UINT32_C(0x0501),
    HENKA_SCRIPT_API_EVENTS_EMIT = UINT32_C(0x0601),
    HENKA_SCRIPT_API_STATE_GET_I32 = UINT32_C(0x0701),
    HENKA_SCRIPT_API_STATE_SET_I32 = UINT32_C(0x0702),
    HENKA_SCRIPT_API_STATE_GET_BOOL = UINT32_C(0x0703),
    HENKA_SCRIPT_API_STATE_SET_BOOL = UINT32_C(0x0704),
    HENKA_SCRIPT_API_AUDIO_STOP = UINT32_C(0x0801),
    HENKA_SCRIPT_API_AUDIO_RESTART = UINT32_C(0x0802),
    HENKA_SCRIPT_API_AUDIO_IS_PLAYING = UINT32_C(0x0803),
    HENKA_SCRIPT_API_AUDIO_PLAY = UINT32_C(0x0804),
    HENKA_SCRIPT_API_AUDIO_PAUSE = UINT32_C(0x0805),
    HENKA_SCRIPT_API_AUDIO_RESUME = UINT32_C(0x0806),
    HENKA_SCRIPT_API_AUDIO_SET_GAIN = UINT32_C(0x0807),
    HENKA_SCRIPT_API_AUDIO_SET_PITCH = UINT32_C(0x0808),
    HENKA_SCRIPT_API_AUDIO_SET_LOOPING = UINT32_C(0x0809),
    HENKA_SCRIPT_API_AUDIO_SET_SPATIAL = UINT32_C(0x080A),
    HENKA_SCRIPT_API_AUDIO_SET_BUS = UINT32_C(0x080B),
    HENKA_SCRIPT_API_AUDIO_SEEK = UINT32_C(0x080C),
    HENKA_SCRIPT_API_PROJECT_STATE_GET_I32 = UINT32_C(0x0901),
    HENKA_SCRIPT_API_PROJECT_STATE_SET_I32 = UINT32_C(0x0902),
    HENKA_SCRIPT_API_PROJECT_STATE_GET_BOOL = UINT32_C(0x0903),
    HENKA_SCRIPT_API_PROJECT_STATE_SET_BOOL = UINT32_C(0x0904)
} henka_script_api_id;

/* Interaction.Try returns HENKA_SCRIPT_API_VALUE_RESULT for ABI consistency.
 * Its successful numeric payload is the henka_interaction_result contract:
 * 0 unavailable, 1 disabled, 2 out of range, and 3 available. A provider
 * must preserve those values; it must not reinterpret them as HENKA_SUCCESS
 * versus a generic failure. */

/* This is a bind-time schema, not a dynamic call payload. Backends resolve
 * these stable IDs once and can retain their own typed/native thunks for the
 * hot path. The names are for diagnostics, tooling, and serialization only. */
typedef struct henka_script_api_function
{
    uint32_t id;
    const char* name;
    henka_script_api_domain domain;
    henka_script_api_value_type return_type;
    uint8_t parameter_count;
    henka_script_api_value_type parameters[HENKA_SCRIPT_API_MAX_PARAMETERS];
} henka_script_api_function;

/* Returns the immutable engine-owned schema. The returned array remains valid
 * for the process lifetime and must not be freed or modified by the caller. */
henka_result henka_script_api_schema_get(
    const henka_script_api_function** out_functions,
    size_t* out_count);

henka_result henka_script_api_schema_find_by_id(
    uint32_t id,
    const henka_script_api_function** out_function);

henka_result henka_script_api_schema_find_by_name(
    const char* name,
    const henka_script_api_function** out_function);

henka_result henka_script_host_create(henka_script_host** out_host);
void henka_script_host_destroy(henka_script_host* host);

/* A host owns only bounded bind-time records. It does not own script source,
 * backend state, runtime entities, or filesystem paths. Those lifetimes are
 * supplied by the later behavior/runtime layers. */
henka_result henka_script_host_bind_api(
    henka_script_host* host,
    uint32_t api_id,
    size_t* out_binding_index);

henka_result henka_script_host_get_binding(
    const henka_script_host* host,
    size_t binding_index,
    const henka_script_api_function** out_function);

size_t henka_script_host_get_binding_count(const henka_script_host* host);

/* Authored per-behavior typed projection into a separately owned project State.
 * The requester key is local to the grant; no script can supply a project identity.
 * The host copies the validated grant list and borrows the live store. */
typedef struct henka_script_project_state_grant
{
    henka_script_state_identity requester, project;
    uint32_t requester_key, project_key;
    henka_script_state_value_type type;
    bool write;
} henka_script_project_state_grant;
henka_result henka_script_project_state_validate_grants(
    const henka_script_project_state_grant* grants,size_t count);
/* Trusted native declaration readers; scripts still use their existing
 * execution context and permission phase. Missing Boolean values are read
 * as absent, never a fabricated stored value. Present mismatched types fail. */
const henka_script_project_state_grant* henka_script_project_state_find_grant(
    const henka_script_project_state_grant* grants,size_t count,
    henka_script_state_identity requester,uint32_t requester_key);
henka_result henka_script_project_state_read_grant(const henka_script_state_store* store,
    const henka_script_project_state_grant* grant,henka_script_state_value_type expected,
    henka_script_state_value* out_value,bool* present);
henka_result henka_script_host_set_project_state(henka_script_host* host,
    henka_script_state_store* store,const henka_script_project_state_grant* grants,size_t count);

/* The state store and execution identity are borrowed. The identity must be
 * set before a behavior callback and cleared afterward; changing it while a
 * host call is dispatching is rejected. State access is enabled only when
 * both entity_id and behavior_id are nonzero. */
henka_result henka_script_host_set_state_store(
    henka_script_host* host,
    henka_script_state_store* store);
henka_result henka_script_host_set_execution_context(
    henka_script_host* host,
    henka_script_state_identity identity);

/* Installs a borrowed, synchronous dispatcher for typed host calls. The
 * dispatcher and user_data must remain valid until replaced or destruction.
 * Host calls are single-threaded and non-reentrant; a dispatcher may emit an
 * event through the host's event queue without recursively invoking the host. */
henka_result henka_script_host_set_dispatcher(
    henka_script_host* host,
    henka_script_host_dispatch_callback callback,
    void* user_data);

/* Validates the immutable schema and argument types before invoking the
 * dispatcher. A void return may omit out_value; all other return values must
 * be returned with the schema-declared type. Events.Emit has a bounded queue
 * fallback when no dispatcher is installed. */
henka_result henka_script_host_invoke(
    henka_script_host* host,
    uint32_t api_id,
    const henka_script_api_value* arguments,
    size_t argument_count,
    henka_script_api_value* out_value);

henka_result henka_script_host_emit_event(
    henka_script_host* host,
    uint32_t event_id,
    uint64_t source_entity,
    uint64_t frame_index);
henka_result henka_script_host_poll_event(
    henka_script_host* host,
    henka_script_event* out_event);
size_t henka_script_host_get_pending_event_count(
    const henka_script_host* host);

#endif

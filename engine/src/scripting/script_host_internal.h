#ifndef HENKA_SCRIPT_HOST_INTERNAL_H
#define HENKA_SCRIPT_HOST_INTERNAL_H
#include <henka/script.h>
#include <henka/scene_behavior_runtime.h>

/* Dialogue lifecycle only: same State authority through a temporary
 * candidate, all other host effects rejected until end. */
henka_result henka_script_host_begin_dialogue_state(henka_script_host* host);
henka_result henka_script_host_end_dialogue_state(henka_script_host* host,bool commit);
henka_result henka_script_host_automatic_dialogue_claim(henka_script_host* host,
    const henka_automatic_dialogue_trigger* trigger,bool claim,bool* eligible);
/* Internal lifecycle authority; merely setting a public execution identity
 * does not admit ProjectState. */
void henka_script_host_begin_project_callback(henka_script_host* host,bool lua,bool writable);
henka_result henka_script_host_end_project_callback(henka_script_host* host);
bool henka_script_host_entity_has_project_write(const henka_script_host* host,uint64_t entity_id);
bool henka_script_host_preflight_lua_api(henka_script_host* host,bool state_api);
void henka_script_host_lua_api_failed(henka_script_host* host,bool project_api);
#endif

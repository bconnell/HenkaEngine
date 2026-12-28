#ifndef SANDBOX3D_PROJECT_ROUTES_H
#define SANDBOX3D_PROJECT_ROUTES_H

#include <henka/persistence.h>
#include <henka/scene_document.h>
#include <henka/script_state.h>
#include <henka/scene_behavior_runtime.h>

#define SANDBOX3D_ROUTE_TOKEN_BYTES 65U

typedef struct sandbox3d_project_hud_field
{
    char token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    henka_script_state_identity project;
    uint32_t key;
    henka_script_state_value_type type;
    char *label,*missing,*when_true,*when_false;
} sandbox3d_project_hud_field;
typedef struct sandbox3d_runtime_scene
{
    char token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    char path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_settings* scope; /* owned normalized read-only runtime binding view */
    henka_scene_document_id player_id;
    henka_script_project_state_grant* project_grants;
    size_t project_grant_count;
    sandbox3d_project_hud_field* hud;
    size_t hud_count;
    bool automatic_dialogue_declared;
    char automatic_dialogue_graph[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_automatic_dialogue_trigger automatic_dialogue;
    uint32_t* automatic_dialogue_keys;
} sandbox3d_runtime_scene;

typedef struct sandbox3d_runtime_route
{
    char token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    char source_token[SANDBOX3D_ROUTE_TOKEN_BYTES],destination_token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    size_t source,destination;
    henka_scene_document_id exit_id,spawn_id;
    henka_script_state_identity condition_identity;
    uint32_t condition_key;
    henka_script_state_value condition_value;
} sandbox3d_runtime_route;

typedef struct sandbox3d_project_routes
{
    sandbox3d_runtime_scene* scenes;
    sandbox3d_runtime_route* routes;
    size_t scene_count,route_count,startup;
    bool project_state_enabled;
} sandbox3d_project_routes;

/* Manifest has already passed the existing unique settings/schema reader.
 * Absent route namespaces return success/null, preserving legacy behavior.
 * All declared paths must be exact existing canonical catalog identities. */
henka_result sandbox3d_project_routes_load(const char* project_root,const henka_settings* manifest,
    const char* canonical_startup,sandbox3d_project_routes** out_routes);
void sandbox3d_project_routes_destroy(sandbox3d_project_routes* routes);
const sandbox3d_runtime_scene* sandbox3d_project_routes_find_scene(const sandbox3d_project_routes* routes,
    const char* canonical_path);
const sandbox3d_runtime_route* sandbox3d_project_routes_find_exit(const sandbox3d_project_routes* routes,
    const sandbox3d_runtime_scene* source,henka_scene_document_id exit_id);

#endif

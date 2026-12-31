#ifndef SANDBOX3D_PROJECT_ROUTES_H
#define SANDBOX3D_PROJECT_ROUTES_H

#include <henka/persistence.h>
#include <henka/scene_document.h>
#include <henka/script_state.h>
#include <henka/scene_behavior_runtime.h>
#include "project_route_travel.h"
#include "route_exhaust_profile.h"
#include "door_state_binding.h"
#include "billiards_binding.h"
#include "air_hockey_binding.h"
#include "foosball_binding.h"
#include "screen_binding.h"

#define SANDBOX3D_ROUTE_TOKEN_BYTES 65U

typedef struct sandbox3d_project_hud_field
{
    char token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    henka_script_state_identity project;
    uint32_t key;
    henka_script_state_value_type type;
    char *label,*missing,*when_true,*when_false;
    bool edge_notice; /* read-only boolean true-transition presentation */
} sandbox3d_project_hud_field;
typedef enum sandbox3d_choice_comparison
{
    SANDBOX3D_CHOICE_COMPARE_NONE=0,
    SANDBOX3D_CHOICE_EQ,SANDBOX3D_CHOICE_NE,SANDBOX3D_CHOICE_LT,
    SANDBOX3D_CHOICE_LE,SANDBOX3D_CHOICE_GT,SANDBOX3D_CHOICE_GE
} sandbox3d_choice_comparison;
typedef struct sandbox3d_choice_bool_term { uint32_t key; bool expected; } sandbox3d_choice_bool_term;
typedef struct sandbox3d_choice_i32_term
{
    uint32_t key;
    sandbox3d_choice_comparison comparison;
    int32_t literal;
} sandbox3d_choice_i32_term;
typedef struct sandbox3d_choice_sum_term { uint32_t key; int32_t cost; } sandbox3d_choice_sum_term;
typedef struct sandbox3d_dialogue_choice_rule
{
    henka_scene_document_id target,behavior;
    henka_dialogue_id graph,node,choice;
    sandbox3d_choice_bool_term* bool_terms;
    sandbox3d_choice_i32_term* int_terms;
    sandbox3d_choice_sum_term* sum_terms;
    size_t bool_count,int_count,sum_count,threshold;
    sandbox3d_choice_comparison sum_comparison;
    bool fixed_budget;
    int32_t budget;
    uint32_t budget_key;
} sandbox3d_dialogue_choice_rule;

typedef struct sandbox3d_dialogue_summary_label
{
    uint32_t key;
    char* label;
} sandbox3d_dialogue_summary_label;
typedef struct sandbox3d_dialogue_summary
{
    henka_scene_document_id target;
    henka_dialogue_id node,choice;
    char *title,*total_label,*budget_label,*prefix;
    bool format_declared,cents;
    sandbox3d_dialogue_summary_label* labels;
    size_t label_count,rule_index;
} sandbox3d_dialogue_summary;
typedef struct sandbox3d_dialogue_sum
{
    int64_t total,budget;
    bool budget_present;
} sandbox3d_dialogue_sum;

typedef struct sandbox3d_automatic_event
{
    char token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    uint64_t order;
    char graph[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_automatic_dialogue_trigger trigger;
    uint32_t* keys;
} sandbox3d_automatic_event;

typedef struct sandbox3d_runtime_scene
{
    char token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    char path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_settings* scope; /* owned normalized read-only runtime binding view */
    henka_scene_document_id player_id;
    bool billiards_declared;
    sandbox3d_billiards_binding billiards;
    bool air_hockey_declared;
    sandbox3d_air_hockey_binding air_hockey;
    bool foosball_declared;
    sandbox3d_foosball_binding foosball;
    sandbox3d_screen_binding* screens;
    size_t screen_count;
    henka_script_project_state_grant* project_grants;
    size_t project_grant_count;
    sandbox3d_door_state_binding* door_states;
    size_t door_state_count;
    sandbox3d_project_hud_field* hud;
    size_t hud_count;
    bool automatic_dialogue_declared;
    char automatic_dialogue_graph[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_automatic_dialogue_trigger automatic_dialogue;
    uint32_t* automatic_dialogue_keys;
    sandbox3d_dialogue_choice_rule* choice_rules;
    size_t choice_rule_count;
    sandbox3d_dialogue_summary* summaries;
    size_t summary_count;
    henka_script_state_identity clock_identity;
    uint32_t clock_key;
    sandbox3d_automatic_event* automatic_events;
    size_t automatic_event_count;
} sandbox3d_runtime_scene;

/* Host-only route commitment: when a route publishes, the target records
 * whether its required Boolean clue was absent or false. A present target
 * is immutable across later routes, saves and re-entry. */
typedef struct sandbox3d_route_cutoff
{
    uint32_t target_key, required_key;
} sandbox3d_route_cutoff;

typedef struct sandbox3d_runtime_route
{
    char token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    char source_token[SANDBOX3D_ROUTE_TOKEN_BYTES],destination_token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    size_t source,destination;
    henka_scene_document_id exit_id,spawn_id;
    henka_script_state_identity condition_identity;
    uint32_t condition_key;
    henka_script_state_value condition_value;
    uint32_t* required_true_keys; /* additional same-requester project grants */
    size_t required_true_count;
    sandbox3d_route_cutoff* cutoffs;
    size_t cutoff_count;
    sandbox3d_route_travel travel;
    char exhaust_profile_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    route_exhaust_profile* exhaust;
} sandbox3d_runtime_route;

typedef struct sandbox3d_project_routes
{
    sandbox3d_runtime_scene* scenes;
    sandbox3d_runtime_route* routes;
    size_t scene_count,route_count,startup;
    bool project_state_enabled;
    const route_exhaust_profile** exhaust_vehicles; /* unique reserved thermal identities */
    size_t exhaust_vehicle_count;
} sandbox3d_project_routes;

/* Manifest has already passed the existing unique settings/schema reader.
 * Absent route namespaces return success/null, preserving legacy behavior.
 * All declared paths must be exact existing canonical catalog identities. */
henka_result sandbox3d_project_routes_load(const char* project_root,const henka_settings* manifest,
    const char* canonical_startup,sandbox3d_project_routes** out_routes);
void sandbox3d_project_routes_destroy(sandbox3d_project_routes* routes);
henka_result sandbox3d_project_routes_validate_exhaust_state(const sandbox3d_project_routes*,
    const henka_script_state_store*);

/* Read-only project route admission, including every required Boolean.
 * Missing, false or mismatched state never permits transition. */
henka_result sandbox3d_project_route_project_allowed(const sandbox3d_runtime_route* route,
    const sandbox3d_runtime_scene* source,bool project_enabled,
    const henka_script_state_store* state,bool* allowed);
const sandbox3d_screen_binding* sandbox3d_project_scene_find_screen(
    const sandbox3d_runtime_scene* scene,henka_scene_document_id id);
const sandbox3d_runtime_scene* sandbox3d_project_routes_find_scene(const sandbox3d_project_routes* routes,
    const char* canonical_path);
const sandbox3d_runtime_route* sandbox3d_project_routes_find_exit(const sandbox3d_project_routes* routes,
    const sandbox3d_runtime_scene* source,henka_scene_document_id exit_id);

/* Same authored runtime scope and live project State used by the player.
 * No matching declaration preserves ordinary availability. */
bool sandbox3d_project_scene_has_choice_rules(const sandbox3d_runtime_scene* scene,
    henka_scene_document_id target);
henka_result sandbox3d_project_scene_choice_available(const sandbox3d_runtime_scene* scene,
    const henka_script_state_store* project_state,henka_scene_document_id target,
    henka_dialogue_id graph,henka_dialogue_id node,henka_dialogue_id choice,bool* available);

/* Apply once to the independently staged route State, after admission and
 * before destination initialization. Denied or invalid routes leave State
 * unchanged. No cutoff changes route permission or exposes a script writer. */
henka_result sandbox3d_project_route_apply_cutoffs(const sandbox3d_runtime_route* route,
    const sandbox3d_runtime_scene* source,henka_script_state_store* state);

const sandbox3d_dialogue_summary* sandbox3d_project_scene_find_summary(const sandbox3d_runtime_scene* scene,
    henka_scene_document_id target,henka_dialogue_id graph,henka_dialogue_id node);
henka_result sandbox3d_project_dialogue_evaluate_sum(const sandbox3d_runtime_scene* scene,
    const henka_script_state_store* state,const sandbox3d_dialogue_choice_rule* rule,
    bool* selected,size_t selected_count,sandbox3d_dialogue_sum* out_sum);
size_t sandbox3d_project_scene_automatic_count(const sandbox3d_runtime_scene* scene);
const henka_automatic_dialogue_trigger* sandbox3d_project_scene_automatic_at(
    const sandbox3d_runtime_scene* scene,size_t index,const char** graph);
henka_result sandbox3d_project_routes_validate_clock_state(const sandbox3d_project_routes* routes,
    const henka_script_state_store* state);
henka_result sandbox3d_project_routes_validate_door_state(const sandbox3d_project_routes* routes,
    const henka_script_state_store* state);

#endif

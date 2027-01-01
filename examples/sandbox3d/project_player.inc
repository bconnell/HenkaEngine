#include "project_dialogue_runtime.h"
#include "play_interaction_hint.h"
#include "project_state_hud.h"
#include "project_dialogue_summary.h"
#include <henka/workspace.h>
#include "editor_font_bootstrap.h"
#include "editor_automation_frame_capture.h"
#include "project_progress.h"
#include "project_routes.h"
#include "project_screen_runtime.h"
#include "project_residence_clock.h"
#include "project_exhaust_player.h"
#include "play_navigation.h"

/* Application-owned automation observes the actual current controller/camera,
 * never a synthetic input or a separate gameplay authority. Only changed
 * observations are emitted, and normal Play never logs a camera pose. */
typedef struct sandbox3d_project_pose_observation
{
    const sandbox3d_runtime_scene* scene;
    henka_scene_document_id actor,target;
    henka_camera camera;
    bool valid;
} sandbox3d_project_pose_observation;

static bool sandbox3d_project_pose_observe(sandbox3d_project_pose_observation* previous,
    bool owned,const sandbox3d_runtime_scene* scene,henka_scene_document_id actor,
    const henka_camera* camera,henka_scene_document_id target)
{
    if(!owned || !previous || !camera || !henka_camera_is_valid(camera))return false;
    if(previous->valid && previous->scene==scene && previous->actor==actor &&
        previous->target==target && henka_camera_equal(&previous->camera,camera))return false;
    *previous=(sandbox3d_project_pose_observation){scene,actor,target,*camera,true};
    return true;
}

/* Direct project playback uses the editor's isolated Play clone. No editor
 * workspace, document writes or project migration are required here. */
typedef struct sandbox3d_project_player
{
    sandbox3d_game_authoring* coordinator;
    henka_scene* edit;
    sandbox3d_audio_runtime* audio;
    sandbox3d_screen_runtime screens;
    henka_result result;
    bool check;
    bool submitted;
    bool verified;
    bool progress_exit_requested;
    bool audio_error_reported;
    bool route_release_input;
    bool pool_mode,pool_input_release,table_exit_release,pool_diagnostic_valid,pool_spot_blocked;
    unsigned pool_power_step;
    float pool_aim;
    henka_camera table_saved_camera;
    sandbox3d_billiards_view pool_report;
    bool air_hockey_mode,air_hockey_input_release,air_hockey_diagnostic_valid;
    sandbox3d_air_hockey_view air_hockey_report;
    bool foosball_mode,foosball_input_release,foosball_diagnostic_valid;
    sandbox3d_foosball_view foosball_report;
    bool route_render_pending;
    const char* route_project_root;
    const sandbox3d_project_routes* routes;
    const sandbox3d_runtime_scene* route_scene;
    henka_script_progress* snapshots;
    henka_script_state_store* project_state;
    sandbox3d_project_dialogue_runtime dialogue;
    henka_ui_context* dialogue_ui;
    henka_ui_font_resource* dialogue_font;
    henka_ui_font_raster_profile* dialogue_profile;
    uint32_t dialogue_scale_numerator,dialogue_scale_denominator;
    bool dialogue_presentation_error_reported;
    bool hint_presentation_error_reported;
    henka_scene_document_id hint_target;
    sandbox3d_project_pose_observation pose_observation;
    sandbox3d_project_hud_runtime state_hud;
    sandbox3d_automation_frame_capture* frame_capture;
    sandbox3d_project_dialogue_summary_runtime summary;
    sandbox3d_project_residence_clock residence;
    sandbox3d_project_exhaust_player exhaust;
    const sandbox3d_runtime_route* travel_route;
    henka_camera_path* travel_path;
    henka_camera_path_player* travel_player;
    sandbox3d_route_visual_rig* travel_rig;
    uint64_t travel_sample;
    bool travel_final_submitted;
} sandbox3d_project_player;

static henka_result sandbox3d_project_player_sync_dialogue_font(
    henka_engine* engine,sandbox3d_project_player* player)
{
    uint32_t numerator=0U,denominator=0U;
    henka_result result=henka_engine_get_window_display_scale(engine,&numerator,&denominator);
    if (result!=HENKA_SUCCESS) return result;
    if (player->dialogue_profile && numerator==player->dialogue_scale_numerator &&
        denominator==player->dialogue_scale_denominator) return HENKA_SUCCESS;
    const sandbox3d_editor_font_file_asset_desc* asset=
        sandbox3d_editor_font_candidate_get_asset(SANDBOX3D_EDITOR_FONT_CANDIDATE_ATKINSON);
    if (!asset) return HENKA_ERROR_INVALID_STATE;
    const henka_ui_font_raster_profile_desc desc={
        UINT64_C(0x48444c47504c4159),numerator,denominator,asset->atlas_width,asset->atlas_height};
    henka_ui_font_raster_profile* profile=NULL;
    henka_ui_font_diagnostic diagnostic;
    result=henka_ui_font_raster_profile_create(player->dialogue_font,&desc,&profile,&diagnostic);
    if (result==HENKA_SUCCESS)
    {
        henka_engine_ui_font_resource_update* update=NULL;
        const henka_ui_font_context_scale_binding binding={player->dialogue_ui,profile};
        result=henka_engine_ui_font_resource_update_prepare(engine,&binding,1U,100U,&update);
        if (result==HENKA_SUCCESS)
        {
            henka_engine_ui_font_resource_update_publish(engine,update);
            henka_ui_font_raster_profile_destroy(player->dialogue_profile);
            player->dialogue_profile=profile;
            player->dialogue_scale_numerator=numerator;
            player->dialogue_scale_denominator=denominator;
            profile=NULL;
        }
    }
    henka_ui_font_raster_profile_destroy(profile);
    return result;
}

static bool sandbox3d_project_player_routes_need_dialogue(const sandbox3d_project_routes* routes)
{
    if (!routes) return false;
    for (size_t i=0U;i<routes->scene_count;++i)
    {
        if(sandbox3d_project_scene_automatic_count(&routes->scenes[i])) return true;
        for (size_t k=0U;k<henka_settings_get_entry_count(routes->scenes[i].scope);++k)
        {
            const char *key=NULL,*value=NULL;
            if (henka_settings_get_entry_at(routes->scenes[i].scope,k,&key,&value)==HENKA_SUCCESS &&
                !strncmp(key,"dialogue.",sizeof("dialogue.")-1U)) return true;
        }
    }
    return false;
}

typedef struct sandbox3d_player_choice_context
{
    const sandbox3d_runtime_scene* scene;
    const sandbox3d_game_authoring* coordinator;
    const henka_script_state_store* project_state;
    henka_scene_document_id target;
} sandbox3d_player_choice_context;

static henka_result sandbox3d_project_player_choice_gate(void* data,henka_dialogue_id graph,
    henka_dialogue_id node,henka_dialogue_id choice,bool* available)
{
    const sandbox3d_player_choice_context* context=data;
    if(!available)return HENKA_ERROR_INVALID_ARGUMENT;
    *available=false;
    if(!context || sandbox3d_game_authoring_get_play_state(context->coordinator)!=SANDBOX3D_PLAY_SESSION_RUNNING)
        return HENKA_ERROR_INVALID_STATE;
    return sandbox3d_project_scene_choice_available(context->scene,context->project_state,context->target,
        graph,node,choice,available);
}

static henka_result sandbox3d_project_player_load_dialogue(sandbox3d_project_dialogue_runtime* runtime,
    const sandbox3d_game_authoring* coordinator,const sandbox3d_runtime_scene* scene,
    const henka_script_state_store* project_state)
{
    henka_result result=sandbox3d_project_dialogue_load(runtime,coordinator,false);
    for(size_t i=0U;result==HENKA_SUCCESS && i<sandbox3d_project_scene_automatic_count(scene);++i)
    {
        const char* graph=NULL;
        const henka_automatic_dialogue_trigger* trigger=sandbox3d_project_scene_automatic_at(scene,i,&graph);
        result=sandbox3d_game_authoring_append_automatic_dialogue(coordinator,
            trigger->requester.entity_id,graph,&runtime->bindings,&runtime->binding_count);
    }
    for(size_t i=0U;result==HENKA_SUCCESS && i<runtime->binding_count;++i)
    {
        sandbox3d_game_dialogue_binding* binding=&runtime->bindings[i];
        if(!sandbox3d_project_scene_has_choice_rules(scene,binding->document_id))continue;
        if(!project_state)return HENKA_ERROR_INVALID_STATE;
        sandbox3d_player_choice_context* context=henka_malloc(sizeof(*context));
        if(!context)return HENKA_ERROR_OUT_OF_MEMORY;
        *context=(sandbox3d_player_choice_context){scene,coordinator,project_state,binding->document_id};
        result=henka_dialogue_set_choice_gate(binding->dialogue,sandbox3d_project_player_choice_gate,context);
        if(result==HENKA_SUCCESS)binding->choice_gate_context=context;
        else henka_free(context);
    }
    return result;
}

static henka_result sandbox3d_project_player_setup_dialogue(
    henka_engine* engine,sandbox3d_project_player* player)
{
    henka_result result=sandbox3d_project_player_load_dialogue(&player->dialogue,player->coordinator,player->route_scene,player->project_state);
    if (result!=HENKA_SUCCESS) return result;
    bool has_interaction=false;
    if (!player->check)
    {
        for (size_t index=0U;index<sandbox3d_game_authoring_get_object_count(player->coordinator);++index)
        {
            henka_scene_document_object object;
            henka_entity entity;
            result=sandbox3d_game_authoring_get_object_at(player->coordinator,index,&entity,&object);
            if (result!=HENKA_SUCCESS) return result;
            if (object.interaction.enabled) { has_interaction=true; break; }
        }
    }
    if (!player->dialogue.binding_count && !sandbox3d_project_player_routes_need_dialogue(player->routes) &&
        !has_interaction && !(player->route_scene && player->route_scene->hud_count) &&
        (player->check || !player->routes)) return HENKA_SUCCESS;
    result=henka_ui_create(&player->dialogue_ui);
    if (result==HENKA_SUCCESS)
        result=henka_ui_set_theme(player->dialogue_ui,HENKA_UI_THEME_DARK);
    if (result==HENKA_SUCCESS)
        result=henka_engine_set_ui_context(engine,player->dialogue_ui);
    if (result==HENKA_SUCCESS)
    {
        const sandbox3d_editor_font_file_asset_desc* asset=
            sandbox3d_editor_font_candidate_get_asset(SANDBOX3D_EDITOR_FONT_CANDIDATE_ATKINSON);
        henka_ui_font_diagnostic diagnostic;
        result=sandbox3d_editor_font_bootstrap_load(henka_engine_get_asset_base_path(engine),
            asset,&player->dialogue_font,&diagnostic);
    }
    if (result==HENKA_SUCCESS) result=sandbox3d_project_player_sync_dialogue_font(engine,player);
    if (player->dialogue_ui) henka_ui_set_visible(player->dialogue_ui,false);
    if (result==HENKA_SUCCESS && player->route_scene && player->route_scene->hud_count && !player->check)
    {
        /* Read restored state before any gameplay callback can trigger a notice. */
        const henka_result baseline=sandbox3d_project_hud_prepare(
            &player->state_hud,player->route_scene,player->project_state);
        if (baseline!=HENKA_SUCCESS)
            fprintf(stderr,"Project State HUD baseline unavailable (%s).\n",henka_result_to_string(baseline));
    }
    return result;
}

static void sandbox3d_project_player_release_dialogue(
    henka_engine* engine,sandbox3d_project_player* player)
{
    sandbox3d_project_dialogue_release(&player->dialogue,player->dialogue_ui);
    sandbox3d_project_dialogue_summary_release(&player->summary);
    sandbox3d_project_hud_release(&player->state_hud);
    if (player->dialogue_ui)
    {
        (void)henka_engine_set_ui_context(engine,NULL);
        henka_ui_destroy(player->dialogue_ui);
        player->dialogue_ui=NULL;
    }
    henka_ui_font_raster_profile_destroy(player->dialogue_profile);
    henka_ui_font_resource_destroy(player->dialogue_font);
    player->dialogue_profile=NULL;
    player->dialogue_font=NULL;
}

static henka_result sandbox3d_project_player_dialogue_event(
    sandbox3d_project_player* player,henka_dialogue_event event)
{
    const henka_result result=sandbox3d_project_dialogue_event(&player->dialogue,player->coordinator,
        event,sandbox3d_automation_input_is_owned(),"project_dialogue");
    if(!sandbox3d_project_dialogue_captures(&player->dialogue))
    {
        henka_ui_set_visible(player->dialogue_ui,false);
        sandbox3d_project_dialogue_summary_release(&player->summary);
    }
    return result;
}

static bool sandbox3d_project_player_has_dialogue(
    const sandbox3d_project_player* player,henka_scene_document_id target)
{
    return sandbox3d_project_dialogue_has_target(&player->dialogue,target);
}

static henka_result sandbox3d_project_player_open_dialogue(
    sandbox3d_project_player* player,henka_scene_document_id target,henka_scene_document_id actor)
{
    if(sandbox3d_project_player_has_dialogue(player,target) && !player->dialogue_ui)
        return HENKA_ERROR_INVALID_STATE;
    const henka_result result=sandbox3d_project_dialogue_open(&player->dialogue,player->coordinator,
        target,actor,sandbox3d_automation_input_is_owned(),"project_dialogue");
    if(sandbox3d_project_dialogue_captures(&player->dialogue)) henka_ui_set_visible(player->dialogue_ui,true);
    return result;
}

static void sandbox3d_project_player_draw_dialogue(henka_engine* engine,sandbox3d_project_player* player,
    int width,int height,bool cancel_pressed)
{
    henka_dialogue_event event={0};
    henka_result result=HENKA_SUCCESS;
    bool begun=false;
    if (width<=0 || height<=0) result=HENKA_ERROR_LIMIT;
    if (result==HENKA_SUCCESS) result=sandbox3d_project_player_sync_dialogue_font(engine,player);
    henka_ui_frame_desc frame={0};
    henka_ui_rect bounds={0};
    if(result==HENKA_SUCCESS) result=sandbox3d_project_dialogue_frame(engine,player->dialogue_ui,width,height,&frame,&bounds);
    const henka_ui_dialogue_summary* summary=NULL;
    henka_result summary_result=HENKA_SUCCESS;
    henka_dialogue_view view={0};
    if(result==HENKA_SUCCESS && !cancel_pressed &&
        henka_dialogue_get_view(player->dialogue.active,&view)==HENKA_SUCCESS && view.node)
    {
        const sandbox3d_dialogue_summary* source=sandbox3d_project_scene_find_summary(player->route_scene,
            player->dialogue.target,view.graph_id,view.node->id);
        if(source)
        {
            summary_result=sandbox3d_project_dialogue_summary_prepare(&player->summary,player->route_scene,
                player->project_state,source);
            if(player->summary.view.revision)summary=&player->summary.view;
        }
        else sandbox3d_project_dialogue_summary_release(&player->summary);
    }
    const henka_result render=sandbox3d_project_dialogue_draw_with_summary(&player->dialogue,player->dialogue_ui,
        result==HENKA_SUCCESS?&frame:NULL,bounds,summary,cancel_pressed,&event,&begun);
    if(result==HENKA_SUCCESS || cancel_pressed) result=render;
    if(result==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE)result=summary_result;
    const henka_result consequence=sandbox3d_project_player_dialogue_event(player,event);
    if (consequence!=HENKA_SUCCESS)
    {
        player->result=consequence;
        fprintf(stderr,"Dialogue consequence failed (%s); Play stops without retry.\n",
            henka_result_to_string(consequence));
        henka_engine_request_exit(engine);
        return;
    }
    if (result!=HENKA_SUCCESS)
    {
        if (!player->dialogue_presentation_error_reported)
            fprintf(stderr,"Dialogue presentation unavailable (%s); gameplay input remains captured; Escape cancels.\n",
                henka_result_to_string(result));
        player->dialogue_presentation_error_reported=true;
        if (!begun) henka_ui_set_visible(player->dialogue_ui,false);
    }
    else player->dialogue_presentation_error_reported=false;
}

/* One shared nonmodal UI frame. The existing interaction hint and optional
 * authored State overlay have independent draw outcomes. HUD errors cannot
 * remove a valid hint or mutate or block gameplay. */
static void sandbox3d_project_player_hint(henka_engine* engine,sandbox3d_project_player* player,
    henka_scene* scene,const henka_camera* camera,henka_scene_document_id actor,
    int width,int height,bool eligible,bool hud_eligible)
{
    henka_scene_document_id displayed=HENKA_INVALID_SCENE_DOCUMENT_ID;
    if (!player->dialogue_ui) return;
    const bool modal=sandbox3d_project_dialogue_captures(&player->dialogue);
    const bool hud_expected=!modal && hud_eligible && player->route_scene && player->route_scene->hud_count;
    henka_result hud_result=HENKA_SUCCESS;
    if (hud_expected)
        hud_result=sandbox3d_project_hud_prepare(&player->state_hud,player->route_scene,player->project_state);
    const bool wants_hud=hud_expected && hud_result==HENKA_SUCCESS && player->state_hud.row_count>0U;
    bool wants_hint=false,hud_drawn=false;
    henka_interaction_desc interaction={0};
    sandbox3d_play_interaction_target target={0};
    if (!modal && eligible && width>0 && height>0)
    {
        const henka_ray ray={camera->position,henka_camera_get_forward(camera)};
        wants_hint=sandbox3d_game_authoring_query_available_interaction(player->coordinator,ray,actor,&target)==HENKA_SUCCESS &&
            target.result==HENKA_INTERACTION_RESULT_AVAILABLE &&
            henka_scene_get_entity_interaction(scene,target.runtime_entity,&interaction)==HENKA_SUCCESS;
    }
    henka_result hint_result=HENKA_SUCCESS;
    if ((wants_hint || wants_hud) && width>0 && height>0)
    {
        henka_result shared=sandbox3d_project_player_sync_dialogue_font(engine,player);
        henka_vec2 logical={0};
        if (shared==HENKA_SUCCESS)
            shared=henka_ui_framebuffer_to_logical(player->dialogue_ui,(henka_vec2){(float)width,(float)height},&logical);
        if (shared==HENKA_SUCCESS)
        {
            henka_ui_frame_desc frame={0};
            frame.framebuffer_width=width;frame.framebuffer_height=height;
            henka_ui_set_visible(player->dialogue_ui,true);
            shared=henka_ui_begin_frame(player->dialogue_ui,&frame);
            if (shared==HENKA_SUCCESS)
            {
                if (wants_hint)
                {
                    const henka_viewport viewport={0,0,(int)logical.x,(int)logical.y};
                    hint_result=sandbox3d_draw_interaction_hint(engine,player->dialogue_ui,viewport,&interaction);
                    if (hint_result==HENKA_SUCCESS) displayed=target.document_id;
                }
                if (wants_hud)
                {
                    /* The hint occupies the bottom center; reserve its
                     * entire vertical footprint for provable non-overlap. */
                    const float reserved=displayed!=HENKA_INVALID_SCENE_DOCUMENT_ID?68.0f:8.0f;
                    const henka_ui_rect area={8.0f,8.0f,logical.x-16.0f,logical.y-8.0f-reserved};
                    if (hud_result==HENKA_SUCCESS)
                    {
                        if (area.width<=0.0f || area.height<=0.0f) hud_result=HENKA_ERROR_LIMIT;
                        else hud_result=sandbox3d_project_hud_draw(&player->state_hud,player->dialogue_ui,area);
                    }
                    hud_drawn=hud_result==HENKA_SUCCESS;
                }
                shared=henka_ui_end_frame(player->dialogue_ui);
            }
        }
        if (shared!=HENKA_SUCCESS)
        {
            if (wants_hint) hint_result=shared;
            if (wants_hud) hud_result=shared;
            displayed=HENKA_INVALID_SCENE_DOCUMENT_ID;hud_drawn=false;
        }
    }
    else if (wants_hud) hud_result=HENKA_ERROR_LIMIT;
    if (wants_hint && hint_result!=HENKA_SUCCESS && !player->hint_presentation_error_reported)
        fprintf(stderr,"Interaction hint presentation unavailable (%s); interaction remains available.\n",henka_result_to_string(hint_result));
    player->hint_presentation_error_reported=wants_hint && hint_result!=HENKA_SUCCESS;
    if (hud_expected && hud_result!=HENKA_SUCCESS && !player->state_hud.error_reported)
        fprintf(stderr,"Project State HUD presentation unavailable (%s); authored state and gameplay remain unchanged.\n",
            henka_result_to_string(hud_result));
    player->state_hud.error_reported=hud_expected && hud_result!=HENKA_SUCCESS;
    if (!modal && displayed==HENKA_INVALID_SCENE_DOCUMENT_ID && !hud_drawn)
        henka_ui_set_visible(player->dialogue_ui,false);
    const bool diagnostics=sandbox3d_automation_input_is_owned();
    sandbox3d_project_hud_report(&player->state_hud,hud_drawn,diagnostics);
    if (displayed!=player->hint_target)
    {
        player->hint_target=displayed;
        if (diagnostics)
        {
            printf("HENKA_AUTOMATION_DIAGNOSTIC project_play_prompt document_id=%llu visible=%u.\n",
                (unsigned long long)displayed,displayed!=HENKA_INVALID_SCENE_DOCUMENT_ID?1U:0U);
            fflush(stdout);
        }
    }
}

static henka_result sandbox3d_project_player_validate_routes(
    const sandbox3d_project_routes* routes,const sandbox3d_runtime_scene* scene,
    const sandbox3d_game_authoring* coordinator,const henka_scene* authored_scene)
{
    if (!routes || !scene || !coordinator || !sandbox3d_game_authoring_has_authored_camera(coordinator))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<routes->route_count;++i)
    {
        const sandbox3d_runtime_route* route=&routes->routes[i];
        if (&routes->scenes[route->source]!=scene) continue;
        bool exit_valid=false,condition_valid=false;
        for (size_t j=0U;j<sandbox3d_game_authoring_get_object_count(coordinator);++j)
        {
            henka_entity entity=HENKA_INVALID_ENTITY;
            henka_scene_document_object object;
            const henka_result result=sandbox3d_game_authoring_get_object_at(coordinator,j,&entity,&object);
            if (result!=HENKA_SUCCESS) return result;
            if (object.id==route->exit_id) exit_valid=object.interaction.enabled && object.id!=scene->player_id;
            if (object.id==route->condition_identity.entity_id)
                for (size_t k=0U;k<object.behavior_count;++k)
                    if (object.behaviors[k].id==route->condition_identity.behavior_id && object.behaviors[k].enabled)
                        condition_valid=true;
        }
        if (!exit_valid || !condition_valid) return HENKA_ERROR_INVALID_ARGUMENT;
        if(route->travel.rig_root)
        {
            henka_entity root=HENKA_INVALID_ENTITY;
            henka_result result=sandbox3d_game_authoring_resolve_visual_rig(coordinator,route->travel.rig_root,false,&root);
            if(result==HENKA_SUCCESS)result=sandbox3d_route_visual_rig_validate_light_sources(
                &route->travel,authored_scene,authored_scene);
            for(size_t j=0U;result==HENKA_SUCCESS && j<route->travel.rig_articulation_count;++j)
            {
                henka_entity joint=HENKA_INVALID_ENTITY;
                result=sandbox3d_game_authoring_resolve_visual_rig_joint(coordinator,route->travel.rig_root,
                    route->travel.rig_articulations[j].document_id,false,&joint);
            }
            if(result!=HENKA_SUCCESS)return result;
        }
    }
    return HENKA_SUCCESS;
}

static void sandbox3d_project_player_route_log(const char* outcome,const sandbox3d_runtime_scene* source,
    const sandbox3d_runtime_scene* destination,henka_result result)
{
    printf("Project route: %s (%s -> %s; %s).\n",outcome,source->path,destination->path,henka_result_to_string(result));
    fflush(stdout);
}

typedef struct sandbox3d_project_route_candidate
{
    henka_scene* edit;
    sandbox3d_game_authoring* coordinator;
    sandbox3d_audio_runtime* audio;
    sandbox3d_project_dialogue_runtime dialogue;
    henka_script_state_store* project_state;
} sandbox3d_project_route_candidate;

static void sandbox3d_project_player_destroy_route_candidate(sandbox3d_project_route_candidate* candidate)
{
    sandbox3d_project_dialogue_release(&candidate->dialogue,NULL);
    sandbox3d_game_authoring_destroy(candidate->coordinator);
    sandbox3d_audio_runtime_destroy(candidate->audio);
    henka_scene_destroy(candidate->edit);
    henka_script_state_store_destroy(candidate->project_state);
    *candidate=(sandbox3d_project_route_candidate){0};
}

static henka_result sandbox3d_project_player_set_spawn_camera(
    henka_engine* engine,sandbox3d_game_authoring* coordinator,henka_scene_document_id expected)
{
    henka_result result=sandbox3d_game_authoring_validate_player_spawn(coordinator,expected);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(coordinator);
    henka_camera camera;
    henka_scene_document_id id=0U;
    int width=0,height=0;
    if (result==HENKA_SUCCESS) result=henka_scene_get_camera(play,&camera);
    if (result==HENKA_SUCCESS) result=sandbox3d_game_authoring_get_player_eye(coordinator,&id,&camera.position);
    if (result==HENKA_SUCCESS && id!=expected) result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS) result=henka_engine_get_framebuffer_size(engine,&width,&height);
    if (result==HENKA_SUCCESS && width>0 && height>0)
        henka_camera_set_aspect_ratio(&camera,(float)width/(float)height);
    if (result==HENKA_SUCCESS) result=henka_scene_set_camera(play,&camera);
    return result;
}

static henka_result sandbox3d_project_player_route_allowed(
    const sandbox3d_project_player* player,const sandbox3d_runtime_route* route,bool* allowed)
{
    *allowed=false;
    if(route->travel.project_condition)
        return sandbox3d_project_route_project_allowed(route,player->route_scene,
            player->routes->project_state_enabled,player->project_state,allowed);
    henka_script_state_value actual={0};
    bool present=false;
    const henka_result result=sandbox3d_game_authoring_read_live_state(player->coordinator,
        route->condition_identity,route->condition_key,&actual,&present);
    if(result==HENKA_SUCCESS && present && actual.type==route->condition_value.type)
        *allowed=actual.type==HENKA_SCRIPT_STATE_VALUE_BOOL?actual.as.boolean==route->condition_value.as.boolean:
            actual.as.i32==route->condition_value.as.i32;
    return result;
}

/* Only an explicit F edge requests a route. Before destructive retirement,
 * destination errors leave source Play and State intact (after legitimate
 * OnInteract and neutral travel simulation). */
static henka_result sandbox3d_project_player_transition(henka_engine* engine,
    sandbox3d_project_player* player,const sandbox3d_runtime_route* route,bool* changed)
{
    *changed=false;
    const sandbox3d_runtime_scene* source=player->route_scene;
    const sandbox3d_runtime_scene* destination=&player->routes->scenes[route->destination];
    bool allowed=false,present=false;
    henka_result result=sandbox3d_project_player_route_allowed(player,route,&allowed);
    if(result!=HENKA_SUCCESS)return result;
    if(!allowed)
    {
        sandbox3d_project_player_route_log("condition denied",source,destination,HENKA_SUCCESS);
        return HENKA_SUCCESS;
    }
    sandbox3d_project_route_candidate candidate={0};
    result=sandbox3d_game_authoring_open_scene_with_engine(player->route_project_root,destination->path,
        engine,&candidate.edit,&candidate.coordinator);
    if (result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_configure_runtime_scope(candidate.coordinator,destination->scope);
    if(result==HENKA_SUCCESS&&destination->billiards_declared)
        result=sandbox3d_game_authoring_configure_billiards(candidate.coordinator,&destination->billiards);
    if(result==HENKA_SUCCESS&&destination->air_hockey_declared)
        result=sandbox3d_game_authoring_configure_air_hockey(candidate.coordinator,&destination->air_hockey);
    if(result==HENKA_SUCCESS&&destination->foosball_declared)
        result=sandbox3d_game_authoring_configure_foosball(candidate.coordinator,&destination->foosball);
    if (result==HENKA_SUCCESS && player->project_state)
    {
        result=henka_script_state_store_clone(player->project_state,&candidate.project_state);
        if(result==HENKA_SUCCESS)result=sandbox3d_project_route_apply_cutoffs(route,source,candidate.project_state);
        if(result==HENKA_SUCCESS)result=sandbox3d_project_residence_prepare(destination,candidate.project_state);
        if (result==HENKA_SUCCESS)
            result=sandbox3d_game_authoring_configure_project_state(candidate.coordinator,candidate.project_state,
                destination->project_grants,destination->project_grant_count);
        if(result==HENKA_SUCCESS&&destination->door_state_count)
            result=sandbox3d_game_authoring_configure_door_states(candidate.coordinator,
                destination->door_states,destination->door_state_count);
    }
    if (result==HENKA_SUCCESS)
        result=sandbox3d_project_player_validate_routes(player->routes,destination,candidate.coordinator,candidate.edit);
    if (result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_restore_progress_snapshot(candidate.coordinator,player->snapshots,
            destination->path,&present);
    if (result==HENKA_SUCCESS)
        result=sandbox3d_project_player_load_dialogue(&candidate.dialogue,candidate.coordinator,destination,candidate.project_state);
    if (result==HENKA_SUCCESS)
        result=sandbox3d_audio_runtime_create(candidate.edit,&candidate.audio);
    if (result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_set_audio_system(candidate.coordinator,
            sandbox3d_audio_runtime_get_system(candidate.audio));
    if (result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_set_audio_asset_manager(candidate.coordinator,henka_engine_get_asset_manager(engine));
    if (result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_start_play(candidate.coordinator);
    if (result==HENKA_SUCCESS)
        result=sandbox3d_project_player_set_spawn_camera(engine,candidate.coordinator,route->spawn_id);
    /* Re-admit against live source and staged ProjectState using only the
     * source requester grant. Lifecycle writes to ProjectState are forbidden;
     * independently verify candidate startup cannot publish revoked admission.
     * No destination snapshot is registered before the recheck. */
    if(result==HENKA_SUCCESS)result=sandbox3d_project_player_route_allowed(player,route,&allowed);
    if(result==HENKA_SUCCESS && allowed && route->travel.project_condition)
        result=sandbox3d_project_route_project_allowed(route,source,
            player->routes->project_state_enabled,candidate.project_state,&allowed);
    if(result==HENKA_SUCCESS && !allowed)
    {
        sandbox3d_project_player_destroy_route_candidate(&candidate);
        sandbox3d_project_player_route_log("candidate condition denied; source retained",source,destination,HENKA_SUCCESS);
        return HENKA_SUCCESS;
    }
    if (result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_stage_progress_snapshot(candidate.coordinator,player->snapshots,destination->path);
    if (result!=HENKA_SUCCESS)
    {
        sandbox3d_project_player_destroy_route_candidate(&candidate);
        sandbox3d_project_player_route_log("candidate rejected; source retained",source,destination,result);
        return HENKA_SUCCESS;
    }
    /* Attribute all actual source residence through this pre-retirement
     * boundary. Failed staging above leaves the source anchor untouched;
     * the next source frame accounts that elapsed once. */
    if(source->clock_key)
        result=sandbox3d_project_residence_now(&player->residence,source,player->project_state,candidate.project_state);
    if(result!=HENKA_SUCCESS)
    {
        sandbox3d_project_player_destroy_route_candidate(&candidate);
        sandbox3d_project_player_route_log("clock admission failed; no save",source,destination,result);
        return result;
    }
    sandbox3d_project_residence_pause(&player->residence);
    /* No rendering or physical audio was published for the candidate.
     * The source snapshot already exists; final capture and active selection
     * now require no allocation. Stop still owns its ordinary callbacks. */
    result=henka_engine_set_scene(engine,NULL);
    if (result==HENKA_SUCCESS) result=sandbox3d_game_authoring_stop_play(player->coordinator);
    if (result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_commit_progress_snapshot(player->coordinator,player->snapshots,source->path);
    if (result==HENKA_SUCCESS) result=henka_script_progress_set_active_scene(player->snapshots,destination->path);
    if (result!=HENKA_SUCCESS)
    {
        sandbox3d_project_player_destroy_route_candidate(&candidate);
        sandbox3d_project_player_route_log("retirement failed; no save",source,destination,result);
        return result;
    }
    sandbox3d_project_dialogue_release(&player->dialogue,player->dialogue_ui);
    sandbox3d_project_dialogue_summary_release(&player->summary);
    if (player->dialogue_ui) henka_ui_set_visible(player->dialogue_ui,false);
    sandbox3d_game_authoring_destroy(player->coordinator);
    sandbox3d_screen_retire(&player->screens);
    sandbox3d_audio_runtime_destroy(player->audio);
    henka_scene_destroy(player->edit);
    player->coordinator=candidate.coordinator;player->edit=candidate.edit;player->audio=candidate.audio;
    henka_script_state_store_destroy(player->project_state);
    player->project_state=candidate.project_state;
    player->dialogue=candidate.dialogue;candidate=(sandbox3d_project_route_candidate){0};
    player->route_scene=destination;
    sandbox3d_project_exhaust_pause(&player->exhaust); /* loading is not active parked time */
    sandbox3d_project_hud_release(&player->state_hud);
    if (destination->hud_count)
    {
        const henka_result baseline=sandbox3d_project_hud_prepare(
            &player->state_hud,destination,player->project_state);
        if (baseline!=HENKA_SUCCESS)
            fprintf(stderr,"Destination State HUD baseline unavailable (%s).\n",henka_result_to_string(baseline));
    }
    player->submitted=false;player->route_release_input=true;player->route_render_pending=true;
    player->audio_error_reported=false;player->dialogue_presentation_error_reported=false;
    result=henka_engine_set_scene(engine,sandbox3d_game_authoring_get_play_scene(player->coordinator));
    if(result==HENKA_SUCCESS)
        result=sandbox3d_project_residence_now(&player->residence,destination,player->project_state,NULL);
    if (result==HENKA_SUCCESS)
    {
        *changed=true;sandbox3d_project_player_route_log("committed",source,destination,HENKA_SUCCESS);
        if(sandbox3d_automation_input_is_owned() && source->clock_key && destination->clock_key)
        {
            uint64_t from=0U,to=0U;bool from_present=false,to_present=false;
            if(henka_script_state_store_get_host_time_ns(player->project_state,source->clock_identity,source->clock_key,
                &from,&from_present)==HENKA_SUCCESS && from_present &&
                henka_script_state_store_get_host_time_ns(player->project_state,destination->clock_identity,destination->clock_key,
                &to,&to_present)==HENKA_SUCCESS && to_present)
            {
                printf("HENKA_AUTOMATION_DIAGNOSTIC project_route_residence source=%s ns=%llu destination=%s ns=%llu.\n",
                    source->path,(unsigned long long)from,destination->path,(unsigned long long)to);
                fflush(stdout);
            }
        }
    }
    return result;
}

static bool sandbox3d_project_player_route_input_held(henka_engine* engine)
{
    return henka_input_action_is_down(engine,HENKA_INPUT_ACTION_INTERACT) ||
        henka_input_action_is_down(engine,HENKA_INPUT_ACTION_MOVE_FORWARD) ||
        henka_input_action_is_down(engine,HENKA_INPUT_ACTION_MOVE_BACK) ||
        henka_input_action_is_down(engine,HENKA_INPUT_ACTION_MOVE_LEFT) ||
        henka_input_action_is_down(engine,HENKA_INPUT_ACTION_MOVE_RIGHT) ||
        henka_input_action_is_down(engine,HENKA_INPUT_ACTION_MOVE_UP) ||
        henka_input_action_is_down(engine,HENKA_INPUT_ACTION_MOVE_DOWN) ||
        sandbox3d_play_keyboard_look_held(engine) || sandbox3d_play_capture_key(engine,false) ||
        sandbox3d_play_gamepad_held(engine) ||
        henka_input_is_mouse_button_down(engine,HENKA_MOUSE_BUTTON_RIGHT);
}

static void sandbox3d_project_player_pump_audio(sandbox3d_project_player* player,
    const henka_camera* camera,double elapsed)
{
    if (player->result == HENKA_SUCCESS && player->audio != NULL)
    {
        henka_result audio = sandbox3d_audio_runtime_update_listener(player->audio, camera);
        if (audio == HENKA_SUCCESS)
            audio = sandbox3d_audio_runtime_pump(player->audio, elapsed);
        /* The optional physical output has a bounded producer queue and
         * device recovery. Expected backpressure or device loss may not
         * terminate or roll back the already advanced Play simulation. */
        if (audio == HENKA_ERROR_LIMIT || audio == HENKA_ERROR_PLATFORM)
        {
            if (!player->audio_error_reported)
                fprintf(stderr, "Project audio output temporarily unavailable (%s); playback remains bounded and will retry.\n",
                    henka_result_to_string(audio));
            player->audio_error_reported = true;
        }
        else
        {
            player->audio_error_reported = false;
            /* Unexpected audio contract errors still fail the player. */
            player->result = audio;
        }
    }
    if(player->result==HENKA_SUCCESS)
        player->result=sandbox3d_screen_update(&player->screens,elapsed,sandbox3d_automation_input_is_owned());

}

/* Combined pose publication reserves space for joint batch, light and camera
 * updates and defensive rollback. No fixed joint ceiling or unchecked sum. */
static bool sandbox3d_project_player_rig_revision_capacity(const henka_scene* scene,
    const sandbox3d_route_travel* travel,bool restore)
{
    const size_t count=travel?travel->rig_articulation_count:0U;
    if(count>(UINT64_MAX-7U)/2U)return false;
    const uint64_t needed=count?(uint64_t)count*2U+(restore?5U:7U):
        (travel && travel->rig_light_count?(restore?4U:7U):(restore?2U:4U));
    return henka_scene_has_render_revision_capacity(scene,needed);
}

/* Restore the source pose before any candidate creation or scene destruction.
 * An externally changed camera is never clobbered; abandon only that lease
 * and propagate the failure. */
static henka_result sandbox3d_project_player_release_travel(sandbox3d_project_player* player)
{
    const henka_result exhaust_result=sandbox3d_project_exhaust_release(&player->exhaust,player->project_state);
    henka_result result=sandbox3d_route_visual_rig_validate(player->travel_rig);
    const sandbox3d_route_travel* travel=player->travel_route?&player->travel_route->travel:NULL;
    const bool articulated=travel && travel->rig_articulation_count;
    if(player->travel_rig && result==HENKA_SUCCESS && player->travel_player)
    {
        result=henka_camera_path_player_validate_pose(player->travel_player);
        if(result==HENKA_SUCCESS && !sandbox3d_project_player_rig_revision_capacity(
            sandbox3d_game_authoring_get_play_scene(player->coordinator),travel,true))result=HENKA_ERROR_LIMIT;
    }
    /* The articulated restore may allocate during preflight. Publish it
     * before the already-validated, nonallocating camera cancellation. */
    if(result==HENKA_SUCCESS && articulated)result=sandbox3d_route_visual_rig_restore(player->travel_rig);
    if(player->travel_player)
    {
        /* Combined rig/camera restore only after both owners validate.
         * Conflicting external ownership is terminal and never clobbered. */
        if(result==HENKA_SUCCESS)result=henka_camera_path_player_cancel(player->travel_player);
        if(result!=HENKA_SUCCESS)(void)henka_camera_path_player_abandon(player->travel_player);
        const henka_result destroyed=henka_camera_path_player_destroy(player->travel_player);
        if(result==HENKA_SUCCESS)result=destroyed;
    }
    if(result==HENKA_SUCCESS && !articulated)result=sandbox3d_route_visual_rig_restore(player->travel_rig);
    sandbox3d_route_visual_rig_destroy(player->travel_rig);player->travel_rig=NULL;
    henka_camera_path_destroy(player->travel_path);
    player->travel_player=NULL;player->travel_path=NULL;player->travel_route=NULL;
    player->travel_sample=0U;player->travel_final_submitted=false;
    return result==HENKA_SUCCESS?exhaust_result:result;
}

static henka_result sandbox3d_project_player_begin_travel(henka_engine* engine,
    sandbox3d_project_player* player,henka_scene* scene,const sandbox3d_runtime_route* route,bool* started)
{
    *started=false;
    bool allowed=false;
    henka_result result=sandbox3d_project_player_route_allowed(player,route,&allowed);
    const sandbox3d_runtime_scene* destination=&player->routes->scenes[route->destination];
    if(result!=HENKA_SUCCESS)return result;
    if(!allowed)
    {
        sandbox3d_project_player_route_log("condition denied",player->route_scene,destination,HENKA_SUCCESS);
        return HENKA_SUCCESS;
    }
    henka_camera camera={0};
    result=henka_scene_get_camera(scene,&camera);
    if(result==HENKA_SUCCESS)result=sandbox3d_route_travel_compile_entry(&route->travel,&camera,&player->travel_path);
    if(result==HENKA_SUCCESS && !player->travel_path)result=HENKA_ERROR_INVALID_STATE;
    if(result==HENKA_SUCCESS && route->travel.rig_root)
    {
        henka_entity root=HENKA_INVALID_ENTITY;
        result=sandbox3d_game_authoring_resolve_visual_rig(player->coordinator,route->travel.rig_root,true,&root);
        if(result==HENKA_SUCCESS)result=sandbox3d_route_visual_rig_validate_light_sources(&route->travel,player->edit,scene);
        const size_t count=route->travel.rig_articulation_count;
        henka_entity* joints=NULL;
        if(result==HENKA_SUCCESS && count)
        {
            if(count>SIZE_MAX/sizeof(*joints))result=HENKA_ERROR_NUMERIC_RANGE;
            else {joints=henka_malloc(count*sizeof(*joints));if(!joints)result=HENKA_ERROR_OUT_OF_MEMORY;}
        }
        for(size_t i=0U;result==HENKA_SUCCESS && i<count;++i)
            result=sandbox3d_game_authoring_resolve_visual_rig_joint(player->coordinator,route->travel.rig_root,
                route->travel.rig_articulations[i].document_id,true,&joints[i]);
        if(result==HENKA_SUCCESS)result=sandbox3d_route_visual_rig_begin_articulated(
            &route->travel,scene,root,joints,count,&camera,&player->travel_rig);
        henka_free(joints);
    }
    if(result==HENKA_SUCCESS && player->travel_rig && !sandbox3d_project_player_rig_revision_capacity(scene,&route->travel,false))
        result=HENKA_ERROR_LIMIT;
    if(result==HENKA_SUCCESS)result=henka_time_monotonic_now_ns(&player->travel_sample);
    if(result==HENKA_SUCCESS)
    {
        if(sandbox3d_route_visual_rig_has_adjustment(player->travel_rig))
            result=henka_camera_path_player_begin_filtered(player->travel_path,scene,
                sandbox3d_route_visual_rig_filter_camera,player->travel_rig,&player->travel_player);
        else result=henka_camera_path_player_begin(player->travel_path,scene,&player->travel_player);
    }
    if(result==HENKA_SUCCESS && route->exhaust)
    {
        henka_camera_path_player_state state;
        double elapsed=0,duration=0;
        result=henka_camera_path_player_get(player->travel_player,&state,&elapsed,&duration);
        if(result==HENKA_SUCCESS)
            result=sandbox3d_project_exhaust_begin(&player->exhaust,engine,scene,route->exhaust,
                player->travel_rig,player->project_state,duration);
        /* The opted-in controller's GPU/storage setup is not driving time. */
        if(result==HENKA_SUCCESS)result=henka_time_monotonic_now_ns(&player->travel_sample);
    }
    if(result!=HENKA_SUCCESS)
    {
        const henka_result released=sandbox3d_project_player_release_travel(player);
        sandbox3d_project_player_route_log("travel rejected; source retained",player->route_scene,destination,result);
        return released;
    }
    player->travel_route=route;
    result=sandbox3d_game_authoring_set_play_input_context(player->coordinator,NULL,NULL,camera.position);
    if(result!=HENKA_SUCCESS){(void)sandbox3d_project_player_release_travel(player);return result;}
    sandbox3d_project_player_hint(engine,player,scene,&camera,player->route_scene->player_id,0,0,false,false);
    sandbox3d_project_player_route_log("travel started",player->route_scene,destination,HENKA_SUCCESS);
    if(sandbox3d_automation_input_is_owned())
    {
        printf("HENKA_AUTOMATION_DIAGNOSTIC project_route_travel_start camera=%.9g,%.9g,%.9g.\n",
            (double)camera.position.x,(double)camera.position.y,(double)camera.position.z);
        fflush(stdout);
    }
    *started=true;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_project_player_travel_frame(henka_engine* engine,
    sandbox3d_project_player* player,henka_scene* scene,double elapsed)
{
    const sandbox3d_runtime_route* route=player->travel_route;
    const sandbox3d_runtime_scene* source=player->route_scene;
    const sandbox3d_runtime_scene* destination=&player->routes->scenes[route->destination];
    const bool cancel=henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE);
    if(cancel)henka_input_consume_key_press(engine,HENKA_KEY_ESCAPE);
    henka_camera camera={0};
    int width=0,height=0;
    henka_result result=henka_scene_get_camera(scene,&camera);
    if(result==HENKA_SUCCESS)result=henka_engine_get_framebuffer_size(engine,&width,&height);
    if(result==HENKA_SUCCESS)result=sandbox3d_game_authoring_set_play_input_context(player->coordinator,NULL,NULL,camera.position);
    if(result==HENKA_SUCCESS)result=sandbox3d_game_authoring_advance_play(player->coordinator,elapsed);
    if(result==HENKA_SUCCESS && source->clock_key)
        result=sandbox3d_project_residence_now(&player->residence,source,player->project_state,NULL);
    if(result!=HENKA_SUCCESS)return result;
    if(cancel)
    {
        player->route_release_input=true;
        result=sandbox3d_project_player_release_travel(player);
        sandbox3d_project_player_route_log("travel cancelled; source retained",source,destination,result);
        if(result==HENKA_SUCCESS)result=henka_scene_get_camera(scene,&camera);
        if(result==HENKA_SUCCESS)sandbox3d_project_player_pump_audio(player,&camera,elapsed);
        return result==HENKA_SUCCESS?player->result:result;
    }
    uint64_t now=0U;
    result=henka_time_monotonic_now_ns(&now);
    if(result!=HENKA_SUCCESS || now<player->travel_sample)
        return result==HENKA_SUCCESS?HENKA_ERROR_INVALID_STATE:result;
    const double seconds=(double)(now-player->travel_sample)/1e9;
    player->travel_sample=now;
    henka_camera_path_player_state state=HENKA_CAMERA_PATH_PLAYING;
    double path_elapsed=0.0,duration=0.0;
    result=sandbox3d_route_visual_rig_validate(player->travel_rig);
    if(result==HENKA_SUCCESS && player->travel_rig)
        result=henka_camera_path_player_validate_pose(player->travel_player);
    if(result==HENKA_SUCCESS && player->travel_rig && !sandbox3d_project_player_rig_revision_capacity(scene,&route->travel,false))
        result=HENKA_ERROR_LIMIT;
    if(result==HENKA_SUCCESS)result=henka_camera_path_player_get(player->travel_player,&state,&path_elapsed,&duration);
    const bool articulated=route->travel.rig_articulation_count!=0U;
    const bool adjusted=sandbox3d_route_visual_rig_has_adjustment(player->travel_rig);
    if(result==HENKA_SUCCESS && adjusted)
    {
        if(state==HENKA_CAMERA_PATH_PLAYING)
        {
            /* Resolve the correction exactly once while both leases still
             * own their current pose. Publish the coordinated rig first,
             * and commit the already-validated camera under its lease. */
            double next=0.0;
            result=henka_camera_path_player_prepare_advance(player->travel_player,seconds,&camera,&next);
            if(result==HENKA_SUCCESS)
            {
                result=sandbox3d_route_visual_rig_apply(player->travel_rig,&camera,next);
                if(result==HENKA_SUCCESS)result=henka_camera_path_player_commit_advance(player->travel_player);
                if(result!=HENKA_SUCCESS)(void)henka_camera_path_player_discard_advance(player->travel_player);
            }
        }
        else result=sandbox3d_route_visual_rig_apply(player->travel_rig,&camera,path_elapsed);
    }
    else
    {
        if(result==HENKA_SUCCESS && articulated)
        {
            /* Sample exactly the next native camera pose first. The rig batch
             * can reject before changing the camera; the subsequent camera
             * advance is already validated and does not allocate. */
            const double remaining=duration-path_elapsed;
            const double next=state==HENKA_CAMERA_PATH_PLAYING?
                (seconds>=remaining?duration:path_elapsed+seconds):path_elapsed;
            result=henka_camera_path_sample(player->travel_path,next,&camera);
            if(result==HENKA_SUCCESS)result=sandbox3d_route_visual_rig_apply(player->travel_rig,&camera,next);
        }
        if(result==HENKA_SUCCESS && state==HENKA_CAMERA_PATH_PLAYING)
            result=henka_camera_path_player_advance(player->travel_player,seconds);
    }
    if(result==HENKA_SUCCESS)result=henka_camera_path_player_get(player->travel_player,&state,&path_elapsed,&duration);
    if(result==HENKA_SUCCESS)result=henka_scene_get_camera(scene,&camera);
    if(result==HENKA_SUCCESS && !adjusted && !articulated)result=sandbox3d_route_visual_rig_apply(player->travel_rig,&camera,path_elapsed);
    if(result==HENKA_SUCCESS)result=sandbox3d_project_exhaust_advance(&player->exhaust,path_elapsed,&camera,
        sandbox3d_automation_input_is_owned());
    if(result!=HENKA_SUCCESS)return result;
    if(width>0 && height>0)
    {
        /* The lease owns pose only; the ordinary responsive lens remains
         * authoritative. A changed aspect ratio does not invalidate pose. */
        henka_camera_set_aspect_ratio(&camera,(float)width/(float)height);
        result=henka_scene_set_camera(scene,&camera);
        if(result!=HENKA_SUCCESS)return result;
        if(state==HENKA_CAMERA_PATH_COMPLETED)
        {
            if(player->travel_final_submitted)
            {
                /* The engine invokes this update only after the previous
                 * frame returned successfully from actual rendering. */
                henka_engine_diagnostics diagnostics={0};
                result=henka_engine_get_diagnostics(engine,&diagnostics);
                if(result==HENKA_SUCCESS && (diagnostics.viewport_shading_mode!=HENKA_VIEWPORT_SHADING_RENDERED ||
                    diagnostics.rendered_scene_draw_calls==0U || diagnostics.rendered_scene_budget_dropped_entities!=0U))result=HENKA_ERROR_INVALID_STATE;
                if(result!=HENKA_SUCCESS)return result;
                if(sandbox3d_automation_input_is_owned())
                {
                    printf("HENKA_AUTOMATION_DIAGNOSTIC project_route_travel_final scene=%s elapsed=%.9g duration=%.9g draw_calls=%llu dropped=%llu camera=%.9g,%.9g,%.9g.\n",
                        source->path,path_elapsed,duration,(unsigned long long)diagnostics.rendered_scene_draw_calls,
                        (unsigned long long)diagnostics.rendered_scene_budget_dropped_entities,
                        (double)camera.position.x,(double)camera.position.y,(double)camera.position.z);
                    fflush(stdout);
                }
                /* Re-read the live source condition after the final frame
                 * and neutral source update; no stale admission token. */
                bool allowed=false;
                result=sandbox3d_project_player_route_allowed(player,route,&allowed);
                const henka_result released=sandbox3d_project_player_release_travel(player);
                player->route_release_input=true;
                if(result==HENKA_SUCCESS)result=released;
                if(result!=HENKA_SUCCESS)return result;
                if(!allowed)
                    sandbox3d_project_player_route_log("travel condition revoked; source retained",source,destination,HENKA_SUCCESS);
                else
                {
                    bool changed=false;
                    result=sandbox3d_project_player_transition(engine,player,route,&changed);
                    if(changed || result!=HENKA_SUCCESS)return result;
                }
                /* Source retained: keep its audio listener and queue active
                 * for this already-admitted simulation frame. */
                result=henka_scene_get_camera(scene,&camera);
                if(result==HENKA_SUCCESS)sandbox3d_project_player_pump_audio(player,&camera,elapsed);
                return result==HENKA_SUCCESS?player->result:result;
            }
            player->travel_final_submitted=true;
        }
    }
    else player->travel_final_submitted=false;
    sandbox3d_project_player_pump_audio(player,&camera,elapsed);
    return player->result;
}

#include "project_billiards_player.inc"
#include "project_air_hockey_player.inc"
#include "project_foosball_player.inc"

/* Capture is a temporary gameplay affordance, never a modal, route or
 * recreational input owner. Failed release stops before changing authority. */
static henka_result sandbox3d_project_player_release_look(henka_engine* engine)
{
    return henka_engine_is_mouse_captured(engine)?henka_engine_set_mouse_capture(engine,false):HENKA_SUCCESS;
}

static void sandbox3d_project_player_frame(henka_engine* engine, double elapsed, void* data)
{
    sandbox3d_project_player* player = data;
    sandbox3d_project_hud_advance(&player->state_hud,elapsed,
        sandbox3d_automation_input_is_owned());
    /* Reuse the editor's existing owned-path capture contract for actual
     * standalone Play, including a frame whose modal or notice is visible. */
    sandbox3d_automation_frame_capture_update(player->frame_capture,engine);
    henka_scene* scene = sandbox3d_game_authoring_get_play_scene(player->coordinator);
    henka_camera camera;
    henka_scene_document_id player_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    int width = 0, height = 0;
    if(!player->check && player->route_scene && player->route_scene->clock_key)
    {
        if(sandbox3d_game_authoring_get_play_state(player->coordinator)!=SANDBOX3D_PLAY_SESSION_RUNNING)
        {
            sandbox3d_project_residence_pause(&player->residence);
            player->result=HENKA_ERROR_INVALID_STATE;henka_engine_request_exit(engine);return;
        }
        player->result=sandbox3d_project_residence_now(&player->residence,player->route_scene,player->project_state,NULL);
        if(player->result!=HENKA_SUCCESS){henka_engine_request_exit(engine);return;}
    }
    if(!player->check)
    {
        player->result=sandbox3d_project_exhaust_parked_now(&player->exhaust,player->project_state);
        if(player->result!=HENKA_SUCCESS){henka_engine_request_exit(engine);return;}
    }
    if (player->route_render_pending)
    {
        if (sandbox3d_automation_input_is_owned())
        {
            henka_engine_diagnostics diagnostics;
            if (henka_engine_get_diagnostics(engine,&diagnostics)==HENKA_SUCCESS)
            {
                printf("HENKA_AUTOMATION_DIAGNOSTIC project_route_render scene=%s draw_calls=%llu dropped=%llu.\n",
                    player->route_scene->path,(unsigned long long)diagnostics.rendered_scene_draw_calls,
                    (unsigned long long)diagnostics.rendered_scene_budget_dropped_entities);
                fflush(stdout);
            }
        }
        player->route_render_pending=false;
    }
    if (player->check || player->travel_route || player->pool_mode || player->air_hockey_mode ||
        player->foosball_mode || sandbox3d_project_dialogue_captures(&player->dialogue) ||
        player->route_release_input || player->table_exit_release)
    {
        henka_input_suspend_gamepad(engine);
        player->result=sandbox3d_project_player_release_look(engine);
        if(player->result!=HENKA_SUCCESS){henka_engine_request_exit(engine);return;}
    }
    if (player->travel_route)
    {
        player->result=sandbox3d_project_player_travel_frame(engine,player,scene,elapsed);
        if(player->result!=HENKA_SUCCESS)henka_engine_request_exit(engine);
        return;
    }
    if(player->foosball_mode)
    {
        player->result=sandbox3d_foosball_frame(engine,player,scene,elapsed);
        if(player->result!=HENKA_SUCCESS)henka_engine_request_exit(engine);
        else player->submitted=true;
        return;
    }
    if(player->air_hockey_mode)
    {
        player->result=sandbox3d_air_hockey_frame(engine,player,scene,elapsed);
        if(player->result!=HENKA_SUCCESS)henka_engine_request_exit(engine);
        else player->submitted=true;
        return;
    }
    if(player->pool_mode)
    {
        player->result=sandbox3d_pool_frame(engine,player,scene,elapsed);
        if(player->result!=HENKA_SUCCESS)henka_engine_request_exit(engine);
        else player->submitted=true;
        return;
    }
    if (player->route_release_input && !sandbox3d_project_player_route_input_held(engine))
        player->route_release_input=false;
    if(player->table_exit_release&&!sandbox3d_table_input_held(engine)&&!sandbox3d_play_gamepad_held(engine))player->table_exit_release=false;
    const bool route_neutral=player->route_release_input||player->table_exit_release;
    const bool modal_at_start=sandbox3d_project_dialogue_captures(&player->dialogue);
    const bool escape_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE);
    const bool capture_release_frame=escape_pressed && !modal_at_start && henka_engine_is_mouse_captured(engine);
    if(capture_release_frame)
    {
        henka_input_consume_key_press(engine,HENKA_KEY_ESCAPE);
        player->result=sandbox3d_project_player_release_look(engine);
        if(player->result!=HENKA_SUCCESS){henka_engine_request_exit(engine);return;}
    }
    /* The engine's post-update Escape fallback must not exit the player
     * after the modal consumes cancellation, including failed layout. */
    if (modal_at_start && escape_pressed)
        henka_input_consume_key_press(engine,HENKA_KEY_ESCAPE);
    if(capture_release_frame)henka_input_suspend_gamepad(engine);
    const bool interaction_pressed=!player->check && !modal_at_start && !route_neutral && !capture_release_frame &&
        (henka_input_action_was_pressed(engine,HENKA_INPUT_ACTION_INTERACT)||
         sandbox3d_play_gamepad_pressed(engine,HENKA_GAMEPAD_WEST));
    /* In an opted-in project F resolves before movement this frame;
     * a simultaneous movement/look input cannot move the opening target
     * or leak into the modal. Legacy projects keep the existing order. */
    const bool dialogue_interaction_frame=interaction_pressed && (player->dialogue.binding_count!=0U || player->routes);
    if(dialogue_interaction_frame)henka_input_suspend_gamepad(engine);
    if (player->check && player->submitted)
    {
        henka_engine_diagnostics diagnostics;
        const henka_result diagnostic_result = henka_engine_get_diagnostics(engine, &diagnostics);
        player->verified = diagnostic_result == HENKA_SUCCESS &&
            diagnostics.viewport_shading_mode == HENKA_VIEWPORT_SHADING_RENDERED &&
            diagnostics.rendered_scene_draw_calls > 0U &&
            diagnostics.rendered_scene_budget_dropped_entities == 0U;
        if (diagnostic_result == HENKA_SUCCESS)
        {
            printf("Project rendered check: %s draw_calls=%llu budget_dropped_entities=%llu rendered=%u.\n",
                player->verified ? "PASS" : "FAIL",
                (unsigned long long)diagnostics.rendered_scene_draw_calls,
                (unsigned long long)diagnostics.rendered_scene_budget_dropped_entities,
                diagnostics.viewport_shading_mode == HENKA_VIEWPORT_SHADING_RENDERED ? 1U : 0U);
            fflush(stdout);
        }
        henka_engine_request_exit(engine);
        return;
    }
    if (escape_pressed && !modal_at_start && !capture_release_frame)
    {
        player->progress_exit_requested=true;
        sandbox3d_project_residence_pause(&player->residence);
        henka_engine_request_exit(engine);
        return;
    }
    player->result = henka_scene_get_camera(scene, &camera);
    if (player->result == HENKA_SUCCESS)
        player->result = henka_engine_get_framebuffer_size(engine, &width, &height);
    if (player->result == HENKA_SUCCESS)
    {
        if (width <= 0 || height <= 0)
        {
            if (modal_at_start) sandbox3d_project_player_draw_dialogue(engine,player,width,height,escape_pressed);
            return;
        }
        henka_camera_set_aspect_ratio(&camera, (float)width / (float)height);
        player->result = sandbox3d_game_authoring_get_player_eye(
            player->coordinator, &player_id, &camera.position);
        if (player->result == HENKA_SUCCESS && !player->check && !modal_at_start && !dialogue_interaction_frame && !route_neutral && !capture_release_frame)
        {
            if(sandbox3d_play_capture_key(engine,true))
            {
                const bool enable=!henka_engine_is_mouse_captured(engine);
                const henka_result toggle=henka_engine_set_mouse_capture(engine,enable);
                if(toggle!=HENKA_SUCCESS)
                {
                    fprintf(stderr,"Standalone mouse capture change unavailable (%s). Keyboard look remains available.\n",henka_result_to_string(toggle));
                    if(!enable)player->result=toggle;
                }
            }
            else if (henka_input_is_mouse_button_down(engine, HENKA_MOUSE_BUTTON_RIGHT) || henka_engine_is_mouse_captured(engine))
            {
                const henka_vec2 delta = henka_input_get_mouse_delta(engine);
                henka_camera_apply_mouse_look(&camera, -delta.x * g_default_mouse_look_sensitivity,
                    -delta.y * g_default_mouse_look_sensitivity);
            }
            if (player->result==HENKA_SUCCESS)
            {
                if (sandbox3d_play_keyboard_look_held(engine))
                    player->result = sandbox3d_play_keyboard_look(&camera, engine, elapsed);
                else if (player_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
                    player->result = sandbox3d_play_gamepad_look(&camera,engine,elapsed);
            }
            if (player->result == HENKA_SUCCESS && player_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
                henka_camera_move_fly(&camera, engine, elapsed);
        }
        if (player->result == HENKA_SUCCESS) player->result = henka_scene_set_camera(scene, &camera);
    }
    if (player->result == HENKA_SUCCESS)
    {
        const bool neutral=modal_at_start||route_neutral||capture_release_frame;
        player->result = sandbox3d_game_authoring_set_play_input_context_with_stick(
            player->coordinator, neutral?NULL:sandbox3d_query_game_authoring_input, engine,camera.position,
            (!neutral&&!dialogue_interaction_frame&&!player->check&&player_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
                ?sandbox3d_play_gamepad_move(engine):(henka_vec2){0.0f,0.0f},
            !neutral&&!dialogue_interaction_frame&&!player->check&&player_id!=HENKA_INVALID_SCENE_DOCUMENT_ID&&
                sandbox3d_play_gamepad_down(engine,HENKA_GAMEPAD_SOUTH));
    }
    if (player->result == HENKA_SUCCESS && interaction_pressed)
    {
        sandbox3d_play_interaction_target target = {0};
        const henka_ray ray = {camera.position, henka_camera_get_forward(&camera)};
        if (dialogue_interaction_frame)
        {
            /* Ask the same authoritative query used by interact. For a
             * bound target only, the still-uncommitted opening frame has
             * neutral gameplay input even during its OnInteract callback. */
            player->result=sandbox3d_game_authoring_query_interaction(player->coordinator,ray,player_id,&target);
            if (player->result==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_AVAILABLE &&
                (sandbox3d_project_player_has_dialogue(player,target.document_id) ||
                 sandbox3d_project_scene_find_screen(player->route_scene,target.document_id) ||
                 sandbox3d_project_routes_find_exit(player->routes,player->route_scene,target.document_id) ||
                 (player->route_scene&&player->route_scene->billiards_declared&&
                    player->route_scene->billiards.table==target.document_id) ||
                 (player->route_scene&&player->route_scene->air_hockey_declared&&
                    player->route_scene->air_hockey.table==target.document_id) ||
                 (player->route_scene&&player->route_scene->foosball_declared&&
                    player->route_scene->foosball.table==target.document_id)))
                player->result=sandbox3d_game_authoring_set_play_input_context(
                    player->coordinator,NULL,NULL,camera.position);
        }
        const bool open_pool=player->result==HENKA_SUCCESS &&
            target.result==HENKA_INTERACTION_RESULT_AVAILABLE && player->route_scene &&
            player->route_scene->billiards_declared && player->route_scene->billiards.table==target.document_id;
        const bool open_air=player->result==HENKA_SUCCESS &&
            target.result==HENKA_INTERACTION_RESULT_AVAILABLE && player->route_scene &&
            player->route_scene->air_hockey_declared && player->route_scene->air_hockey.table==target.document_id;
        const bool open_foos=player->result==HENKA_SUCCESS&&target.result==HENKA_INTERACTION_RESULT_AVAILABLE&&
            player->route_scene&&player->route_scene->foosball_declared&&player->route_scene->foosball.table==target.document_id;
        const sandbox3d_screen_binding* screen=player->result==HENKA_SUCCESS&&
            target.result==HENKA_INTERACTION_RESULT_AVAILABLE?
            sandbox3d_project_scene_find_screen(player->route_scene,target.document_id):NULL;
        if(screen)
        {
            henka_entity display=HENKA_INVALID_ENTITY;bool on=false;
            player->result=sandbox3d_game_authoring_get_play_entity_for_document_id(player->coordinator,screen->screen,&display);
            if(player->result==HENKA_SUCCESS)
            {
                const henka_result media=sandbox3d_screen_toggle(&player->screens,engine,scene,
                    sandbox3d_audio_runtime_get_system(player->audio),player->route_project_root,screen,display,&on);
                if(media!=HENKA_SUCCESS)
                    fprintf(stderr,"Screen power change unavailable (%s).\n",henka_result_to_string(media));
                if(sandbox3d_automation_input_is_owned())
                {
                    printf("HENKA_AUTOMATION_DIAGNOSTIC project_screen_power document_id=%llu on=%d result=%d.\n",
                        (unsigned long long)screen->screen,(int)on,(int)media);fflush(stdout);
                }
            }
        }
        else if(open_foos)
            player->result=sandbox3d_foosball_open(player,&camera,ray,player_id);
        else if(open_air)
            player->result=sandbox3d_air_hockey_open(player,&camera,ray,player_id);
        else if(open_pool)
            player->result=sandbox3d_pool_open(player,&camera,ray,player_id);
        else if (player->result==HENKA_SUCCESS)
            player->result = sandbox3d_game_authoring_interact(
                player->coordinator, ray, player_id, &target);
        if (sandbox3d_automation_input_is_owned())
        {
            printf("HENKA_AUTOMATION_DIAGNOSTIC project_player_interact result=%d eligibility=%d document_id=%llu camera=%.6g,%.6g,%.6g.\n",
                (int)player->result, (int)target.result, (unsigned long long)target.document_id,
                (double)camera.position.x, (double)camera.position.y, (double)camera.position.z);
            fflush(stdout);
        }
        if(open_foos)
        {
            if(player->result==HENKA_SUCCESS)player->result=sandbox3d_project_player_release_look(engine);
            if(player->result==HENKA_SUCCESS)player->result=sandbox3d_foosball_frame(engine,player,scene,elapsed);
            if(player->result!=HENKA_SUCCESS)henka_engine_request_exit(engine);
            else player->submitted=true;
            return;
        }
        if(open_air)
        {
            if(player->result==HENKA_SUCCESS)player->result=sandbox3d_project_player_release_look(engine);
            if(player->result==HENKA_SUCCESS)player->result=sandbox3d_air_hockey_frame(engine,player,scene,elapsed);
            if(player->result!=HENKA_SUCCESS)henka_engine_request_exit(engine);
            else player->submitted=true;
            return;
        }
        if(open_pool)
        {
            if(player->result==HENKA_SUCCESS)player->result=sandbox3d_project_player_release_look(engine);
            if(player->result==HENKA_SUCCESS)player->result=sandbox3d_pool_frame(engine,player,scene,elapsed);
            if(player->result!=HENKA_SUCCESS)henka_engine_request_exit(engine);
            else player->submitted=true;
            return;
        }
        if (player->result==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_AVAILABLE)
        {
            const sandbox3d_runtime_route* route=sandbox3d_project_routes_find_exit(player->routes,
                player->route_scene,target.document_id);
            if (route)
            {
                bool changed=false;
                if (player_id!=player->route_scene->player_id) player->result=HENKA_ERROR_INVALID_STATE;
                else if(route->travel.key_count)
                {
                    player->result=sandbox3d_project_player_begin_travel(engine,player,scene,route,&changed);
                    if(changed)
                    {
                        /* Account the preceding frame's simulation debt
                         * without applying its input or advancing the newly
                         * acquired path before the initial pose is rendered. */
                        if(player->result==HENKA_SUCCESS)player->result=sandbox3d_project_player_release_look(engine);
                        if(player->result==HENKA_SUCCESS)player->result=sandbox3d_game_authoring_advance_play(player->coordinator,elapsed);
                        if(player->result==HENKA_SUCCESS && player->travel_rig)
                            player->result=sandbox3d_route_visual_rig_validate(player->travel_rig);
                        if(player->result==HENKA_SUCCESS && player->travel_rig)
                            player->result=henka_camera_path_player_validate_pose(player->travel_player);
                        if(player->result==HENKA_SUCCESS && player->route_scene->clock_key)
                            player->result=sandbox3d_project_residence_now(&player->residence,player->route_scene,player->project_state,NULL);
                        if(player->result==HENKA_SUCCESS)sandbox3d_project_player_pump_audio(player,&camera,elapsed);
                        if(player->result!=HENKA_SUCCESS)henka_engine_request_exit(engine);
                        else player->submitted=true;
                        return;
                    }
                }
                else player->result=sandbox3d_project_player_transition(engine,player,route,&changed);
                if (changed)
                {
                    if(player->result==HENKA_SUCCESS)player->result=sandbox3d_project_player_release_look(engine);
                    if(player->result!=HENKA_SUCCESS)henka_engine_request_exit(engine);
                    return;
                }
                if (player->result!=HENKA_SUCCESS)
                { henka_engine_request_exit(engine);return; }
            }
            else if(!screen)player->result=sandbox3d_project_player_open_dialogue(player,target.document_id,player_id);
        }
    }
    if (player->result==HENKA_SUCCESS && sandbox3d_project_dialogue_captures(&player->dialogue))
    {
        /* Capture is independent of presentation success. Neutral input
         * applies for the entire opening/closing frame, not only the UI
         * draw. Other world simulation/audio retain their existing clocks. */
        player->result=sandbox3d_project_player_release_look(engine);
        if(player->result==HENKA_SUCCESS)player->result=sandbox3d_game_authoring_set_play_input_context(
            player->coordinator,NULL,NULL,camera.position);
        if (player->result==HENKA_SUCCESS)
            sandbox3d_project_player_draw_dialogue(engine,player,width,height,escape_pressed);
    }
    if (player->result == HENKA_SUCCESS)
        player->result = player->check ? sandbox3d_game_authoring_tick_play(player->coordinator) :
            sandbox3d_game_authoring_advance_play(player->coordinator, elapsed);
    if (player->result == HENKA_SUCCESS && player_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        player->result = sandbox3d_game_authoring_get_player_eye(
            player->coordinator, &player_id, &camera.position);
        if (player->result == HENKA_SUCCESS) player->result = henka_scene_set_camera(scene,&camera);
    }
    if(player->result==HENKA_SUCCESS && !player->check && player->route_scene && player->route_scene->clock_key)
        player->result=sandbox3d_project_residence_now(&player->residence,player->route_scene,player->project_state,NULL);
    /* Automatic START is evaluated only after a successful update, without
     * another interaction/modal/route owning this frame. The next frame
     * presents the committed modal, so the opening frame's input cannot
     * select its first choice. No authored files or separate once store. */
    if(player->result==HENKA_SUCCESS && !player->check && !modal_at_start && !interaction_pressed &&
        !route_neutral && !capture_release_frame && !sandbox3d_project_dialogue_captures(&player->dialogue) &&
        sandbox3d_project_scene_automatic_count(player->route_scene))
    {
        if(!player->dialogue_ui || player_id!=player->route_scene->player_id)
            player->result=HENKA_ERROR_INVALID_STATE;
        else
        {
            for(size_t i=0U;player->result==HENKA_SUCCESS &&
                !sandbox3d_project_dialogue_captures(&player->dialogue) &&
                i<sandbox3d_project_scene_automatic_count(player->route_scene);++i)
            {
                const henka_automatic_dialogue_trigger* trigger=sandbox3d_project_scene_automatic_at(player->route_scene,i,NULL);
                player->result=sandbox3d_project_dialogue_try_automatic(&player->dialogue,player->coordinator,
                    player_id,trigger,sandbox3d_automation_input_is_owned(),"project_dialogue");
                if(player->result==HENKA_SUCCESS && sandbox3d_project_dialogue_captures(&player->dialogue) &&
                    trigger->after_nanoseconds && sandbox3d_automation_input_is_owned())
                {
                    uint64_t observed=0U;bool present=false;
                    if(henka_script_state_store_get_host_time_ns(player->project_state,trigger->clock_identity,
                        trigger->clock_key,&observed,&present)==HENKA_SUCCESS && present)
                    {
                        printf("HENKA_AUTOMATION_DIAGNOSTIC project_timed_dialogue target=%llu elapsed_ns=%llu threshold_ns=%llu.\n",
                            (unsigned long long)trigger->requester.entity_id,(unsigned long long)observed,
                            (unsigned long long)trigger->after_nanoseconds);
                        fflush(stdout);
                    }
                }
            }
            if(player->result==HENKA_SUCCESS && sandbox3d_project_dialogue_captures(&player->dialogue))
            {
                player->result=sandbox3d_project_player_release_look(engine);
                if(player->result==HENKA_SUCCESS)
                {
                    henka_ui_set_visible(player->dialogue_ui,true);
                    player->result=sandbox3d_game_authoring_set_play_input_context(player->coordinator,NULL,NULL,camera.position);
                }
            }
        }
    }
    sandbox3d_project_player_pump_audio(player,&camera,elapsed);
    if (player->result==HENKA_SUCCESS && !player->check)
    {
        sandbox3d_project_player_hint(engine,player,scene,&camera,player_id,width,height,
            !modal_at_start && !dialogue_interaction_frame && !route_neutral,
            !modal_at_start && !route_neutral);
        const henka_scene_document_id current_target=player->dialogue_ui?player->hint_target:HENKA_INVALID_SCENE_DOCUMENT_ID;
        if(sandbox3d_project_pose_observe(&player->pose_observation,sandbox3d_automation_input_is_owned(),
                player->route_scene,player_id,&camera,current_target))
        {
            printf("HENKA_AUTOMATION_DIAGNOSTIC project_play_pose scene=%s actor=%llu target=%llu camera=%.9g,%.9g,%.9g yaw=%.9g pitch=%.9g.\n",
                player->route_scene?player->route_scene->token:"legacy",
                (unsigned long long)player_id,(unsigned long long)current_target,
                (double)camera.position.x,(double)camera.position.y,(double)camera.position.z,
                (double)camera.yaw_radians,(double)camera.pitch_radians);
            fflush(stdout);
        }
    }
    if (player->result != HENKA_SUCCESS) henka_engine_request_exit(engine);
    else player->submitted = true;
}

static int sandbox3d_run_project_with_progress_mode(const char* root,bool check,
    const char* project_id,const char* slot,bool migrate_hcp1)
{
    const bool progress=project_id!=NULL || slot!=NULL;
    if ((progress && (check || !project_id || !slot)) || (migrate_hcp1 && !progress))
        return 1;
    char* preference_root=NULL;
    sandbox3d_project_progress_lock* progress_lock=NULL;
    sandbox3d_project_routes* routes=NULL;
    henka_script_progress* snapshots=NULL;
    char canonical_scene[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES]={0};
    sandbox3d_project_player player = {0};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    player.check = check;
    config.application_name = "Henka Player";
    config.window_width = 1280;
    config.window_height = 720;
    config.window_start_hidden = check;
    config.enable_vsync = !check;
    config.on_update = sandbox3d_project_player_frame;
    config.user_data = &player;
    henka_result result=progress ? sandbox3d_project_progress_validate_options(project_id,slot) : HENKA_SUCCESS;
    if (result==HENKA_SUCCESS && progress)
        result=sandbox3d_project_progress_resolve_user_root(root,&preference_root);
    if (progress) config.user_data_base_path=preference_root;
    if (result==HENKA_SUCCESS) result=henka_engine_create(&config,&engine);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_game_authoring_open_project_with_engine(
            root, engine, &player.edit, &player.coordinator);
    if (result==HENKA_SUCCESS)
    {
        henka_settings* manifest=NULL;
        result=sandbox3d_game_authoring_read_runtime_manifest(player.coordinator,&manifest);
        if (result==HENKA_SUCCESS) result=sandbox3d_project_routes_load(root,manifest,
            sandbox3d_game_authoring_get_relative_path(player.coordinator),&routes);
        henka_settings_destroy(manifest);
    }
    if (result==HENKA_SUCCESS && migrate_hcp1 && !routes)
        result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS && routes)
    {
        player.routes=routes;player.route_project_root=root;player.route_scene=&routes->scenes[routes->startup];
        memcpy(canonical_scene,player.route_scene->path,strlen(player.route_scene->path)+1U);
        result=henka_script_progress_create(routes->scene_count,&snapshots);
        if (result==HENKA_SUCCESS) player.snapshots=snapshots;
        if (result==HENKA_SUCCESS && routes->project_state_enabled)
            result=henka_script_progress_enable_project_state(snapshots);
    }
    else if (result==HENKA_SUCCESS && progress)
        result=sandbox3d_project_progress_canonical_scene(root,
            sandbox3d_game_authoring_get_relative_path(player.coordinator),canonical_scene);
    if (result==HENKA_SUCCESS && progress)
    {
        result=sandbox3d_project_progress_lock_acquire(root,
            henka_engine_get_user_data_base_path(engine),slot,&progress_lock);
        if (result!=HENKA_SUCCESS)
            fprintf(stderr,"Project progress slot unavailable (%s); it may be in use or inaccessible.\n",henka_result_to_string(result));
    }
    if (result==HENKA_SUCCESS && progress)
    {
        bool present=false;
        if (routes)
            result=henka_script_progress_load(snapshots,sandbox3d_project_progress_lock_get_io_root(progress_lock),
                slot,project_id,migrate_hcp1?canonical_scene:NULL,&present);
        else
            result=sandbox3d_game_authoring_load_restart_checkpoint(player.coordinator,
                sandbox3d_project_progress_lock_get_io_root(progress_lock),slot,project_id,canonical_scene,&present);
        if (result==HENKA_SUCCESS && routes && present)
        {
            for (size_t i=0U;i<henka_script_progress_get_scene_count(snapshots);++i)
                if (!sandbox3d_project_routes_find_scene(routes,henka_script_progress_get_scene_at(snapshots,i)))
                    result=HENKA_ERROR_INVALID_ARGUMENT;
            if (result==HENKA_SUCCESS)
            {
                const sandbox3d_runtime_scene* restored=sandbox3d_project_routes_find_scene(routes,
                    henka_script_progress_get_active_scene(snapshots));
                if (!restored) result=HENKA_ERROR_INVALID_ARGUMENT;
                else if (restored!=player.route_scene)
                {
                    henka_scene* next_scene=NULL;
                    sandbox3d_game_authoring* next_coordinator=NULL;
                    result=sandbox3d_game_authoring_open_scene_with_engine(root,restored->path,engine,
                        &next_scene,&next_coordinator);
                    if (result==HENKA_SUCCESS)
                    {
                        sandbox3d_game_authoring_destroy(player.coordinator);
                        henka_scene_destroy(player.edit);
                        player.coordinator=next_coordinator;player.edit=next_scene;player.route_scene=restored;
                    }
                }
            }
        }
        if (result==HENKA_SUCCESS)
        {
            printf("Project progress: %s.\n",present ? "restored" : "new slot");
            fflush(stdout);
        }
        else fprintf(stderr,"Project progress restore failed (%s); checkpoint not replaced.\n",henka_result_to_string(result));
    }
    if (result==HENKA_SUCCESS && routes && routes->project_state_enabled)
    {
        bool present=false;
        result=henka_script_progress_clone_project_state(snapshots,&player.project_state,&present);
        if (result==HENKA_SUCCESS && !present) result=henka_script_state_store_create(&player.project_state);
        for (size_t i=0U;result==HENKA_SUCCESS && i<routes->scene_count;++i)
        for (size_t j=0U;result==HENKA_SUCCESS && j<routes->scenes[i].project_grant_count;++j)
        {
            const henka_script_project_state_grant* grant=&routes->scenes[i].project_grants[j];
            henka_script_state_value value={0};
            result=henka_script_state_store_get(player.project_state,grant->project,grant->project_key,&value,&present);
            if (result==HENKA_SUCCESS && present && value.type!=grant->type) result=HENKA_ERROR_INVALID_STATE;
        }
        if(result==HENKA_SUCCESS)result=sandbox3d_project_routes_validate_clock_state(routes,player.project_state);
        if(result==HENKA_SUCCESS)result=sandbox3d_project_routes_validate_door_state(routes,player.project_state);
        if(result==HENKA_SUCCESS)result=sandbox3d_project_routes_validate_exhaust_state(routes,player.project_state);
        if(result==HENKA_SUCCESS)result=sandbox3d_project_exhaust_initialize(&player.exhaust,engine,
            routes,player.project_state,check);
        if(result==HENKA_SUCCESS && !check)result=sandbox3d_project_residence_prepare(player.route_scene,player.project_state);
        if (result==HENKA_SUCCESS) result=henka_script_progress_put_project_state(snapshots,player.project_state);
    }
    if (result==HENKA_SUCCESS && routes)
    {
        result=sandbox3d_game_authoring_configure_runtime_scope(player.coordinator,player.route_scene->scope);
        if(result==HENKA_SUCCESS&&player.route_scene->billiards_declared)
            result=sandbox3d_game_authoring_configure_billiards(player.coordinator,&player.route_scene->billiards);
        if(result==HENKA_SUCCESS&&player.route_scene->air_hockey_declared)
            result=sandbox3d_game_authoring_configure_air_hockey(player.coordinator,&player.route_scene->air_hockey);
        if(result==HENKA_SUCCESS&&player.route_scene->foosball_declared)
            result=sandbox3d_game_authoring_configure_foosball(player.coordinator,&player.route_scene->foosball);
        if (result==HENKA_SUCCESS && player.project_state)
            result=sandbox3d_game_authoring_configure_project_state(player.coordinator,player.project_state,
                player.route_scene->project_grants,player.route_scene->project_grant_count);
        if(result==HENKA_SUCCESS&&player.route_scene->door_state_count)
            result=sandbox3d_game_authoring_configure_door_states(player.coordinator,
                player.route_scene->door_states,player.route_scene->door_state_count);
        if (result==HENKA_SUCCESS) result=sandbox3d_project_player_validate_routes(routes,player.route_scene,player.coordinator,player.edit);
        bool present=false;
        if (result==HENKA_SUCCESS) result=sandbox3d_game_authoring_restore_progress_snapshot(
            player.coordinator,snapshots,player.route_scene->path,&present);
    }
    if (result == HENKA_SUCCESS)
        result = sandbox3d_project_player_setup_dialogue(engine,&player);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_audio_runtime_create(player.edit, &player.audio);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_game_authoring_set_audio_system(player.coordinator,
            sandbox3d_audio_runtime_get_system(player.audio));
    if (result == HENKA_SUCCESS)
        result = sandbox3d_game_authoring_set_audio_asset_manager(player.coordinator,
            henka_engine_get_asset_manager(engine));
    if (result == HENKA_SUCCESS)
        result = sandbox3d_game_authoring_start_play(player.coordinator);
    if (result==HENKA_SUCCESS && routes)
    {
        result=sandbox3d_project_player_set_spawn_camera(engine,player.coordinator,player.route_scene->player_id);
        if (result==HENKA_SUCCESS) result=sandbox3d_game_authoring_stage_progress_snapshot(
            player.coordinator,snapshots,player.route_scene->path);
        if (result==HENKA_SUCCESS) result=henka_script_progress_set_active_scene(snapshots,player.route_scene->path);
    }
    if (result == HENKA_SUCCESS)
        result = henka_engine_set_scene(engine, sandbox3d_game_authoring_get_play_scene(player.coordinator));
    if (result == HENKA_SUCCESS)
        result = henka_engine_set_viewport_shading_mode(engine, HENKA_VIEWPORT_SHADING_RENDERED);
    if(result==HENKA_SUCCESS && !check)
        result=sandbox3d_project_residence_now(&player.residence,player.route_scene,player.project_state,NULL);
    if (result==HENKA_SUCCESS && !check && sandbox3d_automation_input_is_owned())
        result=sandbox3d_automation_frame_capture_create(&player.frame_capture);
    if (result == HENKA_SUCCESS) result = henka_engine_run(engine);
    sandbox3d_automation_frame_capture_destroy(player.frame_capture);
    player.frame_capture=NULL;
    sandbox3d_project_residence_pause(&player.residence);
    if (result == HENKA_SUCCESS) result = player.result;
    const henka_result travel_released=sandbox3d_project_player_release_travel(&player);
    if(result==HENKA_SUCCESS)result=travel_released;
    if (result == HENKA_SUCCESS && check && !player.verified) result = HENKA_ERROR_INVALID_STATE;
    /* The opt-in explicit save action is nonmodal Escape after at least
     * one successful frame. SDL can map SIGTERM to an ordinary quit; a
     * successful Stop alone does not establish intentional save authority. */
    const bool save_requested=player.progress_exit_requested && player.submitted &&
        player.dialogue.active==NULL;
    if (engine)
    {
        const henka_result look_released=sandbox3d_project_player_release_look(engine);
        if(result==HENKA_SUCCESS)result=look_released;
        sandbox3d_project_player_release_dialogue(engine,&player);
        const henka_result detach=henka_engine_set_scene(engine,NULL);
        if (progress && result==HENKA_SUCCESS) result=detach;
    }
    if (player.coordinator)
    {
        if (sandbox3d_game_authoring_get_play_scene(player.coordinator))
        {
            const henka_result stop = sandbox3d_game_authoring_stop_play(player.coordinator);
            if (result == HENKA_SUCCESS) result = stop;
            if (result==HENKA_SUCCESS && progress && save_requested)
            {
                if (routes)
                {
                    result=sandbox3d_game_authoring_commit_progress_snapshot(player.coordinator,snapshots,player.route_scene->path);
                    if (result==HENKA_SUCCESS && player.project_state)
                        result=henka_script_progress_replace_existing_project_state(snapshots,player.project_state);
                    if (result==HENKA_SUCCESS) result=henka_script_progress_save(snapshots,
                        sandbox3d_project_progress_lock_get_io_root(progress_lock),slot,project_id,migrate_hcp1?canonical_scene:NULL);
                }
                else result=sandbox3d_game_authoring_save_restart_checkpoint(player.coordinator,
                    sandbox3d_project_progress_lock_get_io_root(progress_lock),slot,project_id,canonical_scene);
                if (result==HENKA_SUCCESS)
                {
                    printf("Project progress: saved.\n");
                    fflush(stdout);
                }
            }
            else if (result==HENKA_SUCCESS && progress)
                fprintf(stderr,"Project progress: not saved (use Escape outside dialogue to save and exit).\n");
        }
        sandbox3d_game_authoring_destroy(player.coordinator);
    }
    sandbox3d_project_exhaust_destroy_retired(&player.exhaust);
    sandbox3d_screen_retire(&player.screens);
    if (player.audio) sandbox3d_audio_runtime_destroy(player.audio);
    if (player.edit) henka_scene_destroy(player.edit);
    henka_script_state_store_destroy(player.project_state);
    henka_script_progress_destroy(snapshots);
    sandbox3d_project_routes_destroy(routes);
    sandbox3d_project_progress_lock_release(progress_lock);
    henka_free(preference_root);
    if (engine) henka_engine_destroy(engine);
    if (result != HENKA_SUCCESS)
        fprintf(stderr, "Project playback failed: %s\n", henka_result_to_string(result));
    return result == HENKA_SUCCESS ? 0 : 1;
}


static int sandbox3d_run_project_with_progress(const char* root,bool check,const char* project_id,const char* slot)
{
    return sandbox3d_run_project_with_progress_mode(root,check,project_id,slot,false);
}

static int sandbox3d_run_project(const char* root,bool check)
{
    return sandbox3d_run_project_with_progress(root,check,NULL,NULL);
}

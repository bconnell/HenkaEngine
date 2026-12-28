#include <henka/ui_dialogue.h>
#include <henka/workspace.h>
#include "editor_font_bootstrap.h"

/* Direct project playback uses the editor's isolated Play clone. No editor
 * workspace, document writes or project migration are required here. */
typedef struct sandbox3d_project_player
{
    sandbox3d_game_authoring* coordinator;
    henka_scene* edit;
    sandbox3d_audio_runtime* audio;
    henka_result result;
    bool check;
    bool submitted;
    bool verified;
    bool audio_error_reported;
    sandbox3d_game_dialogue_binding* dialogue_bindings;
    size_t dialogue_binding_count;
    henka_dialogue* active_dialogue;
    henka_scene_document_id dialogue_target;
    henka_scene_document_id dialogue_actor;
    henka_dialogue_event last_dialogue_event;
    henka_scene_document_id last_dialogue_target;
    henka_ui_context* dialogue_ui;
    henka_ui_dialogue dialogue_widget;
    henka_ui_font_resource* dialogue_font;
    henka_ui_font_raster_profile* dialogue_profile;
    uint32_t dialogue_scale_numerator,dialogue_scale_denominator;
    bool dialogue_presentation_error_reported;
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

static henka_result sandbox3d_project_player_setup_dialogue(
    henka_engine* engine,sandbox3d_project_player* player)
{
    henka_result result=sandbox3d_game_authoring_load_dialogue_bindings(player->coordinator,
        &player->dialogue_bindings,&player->dialogue_binding_count);
    if (result!=HENKA_SUCCESS || !player->dialogue_binding_count) return result;
    result=henka_ui_create(&player->dialogue_ui);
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
    return result;
}

static void sandbox3d_project_player_release_dialogue(
    henka_engine* engine,sandbox3d_project_player* player)
{
    if (player->dialogue_ui)
    {
        (void)henka_engine_set_ui_context(engine,NULL);
        henka_ui_dialogue_reset(&player->dialogue_widget,player->dialogue_ui);
        henka_ui_destroy(player->dialogue_ui);
        player->dialogue_ui=NULL;
    }
    henka_ui_font_raster_profile_destroy(player->dialogue_profile);
    henka_ui_font_resource_destroy(player->dialogue_font);
    sandbox3d_game_authoring_destroy_dialogue_bindings(player->dialogue_bindings,player->dialogue_binding_count);
    player->dialogue_profile=NULL;
    player->dialogue_font=NULL;
    player->dialogue_bindings=NULL;
    player->dialogue_binding_count=0U;
    player->active_dialogue=NULL;
    player->dialogue_target=HENKA_INVALID_SCENE_DOCUMENT_ID;
}

static henka_result sandbox3d_project_player_dialogue_event(
    sandbox3d_project_player* player,henka_dialogue_event event)
{
    if (event.kind==HENKA_DIALOGUE_EVENT_NONE) return HENKA_SUCCESS;
    sandbox3d_game_dialogue_binding* binding=NULL;
    for (size_t i=0U;i<player->dialogue_binding_count;++i)
        if (player->dialogue_bindings[i].document_id==player->dialogue_target &&
            player->dialogue_bindings[i].dialogue==player->active_dialogue)
        {
            binding=&player->dialogue_bindings[i];
            break;
        }
    if (!binding) return HENKA_ERROR_INVALID_STATE;
    const henka_result result=sandbox3d_game_authoring_dispatch_dialogue(
        player->coordinator,binding,player->dialogue_actor,&event);
    player->last_dialogue_event=event;
    player->last_dialogue_target=player->dialogue_target;
    if (sandbox3d_automation_input_is_owned())
    {
        printf("HENKA_AUTOMATION_DIAGNOSTIC project_dialogue event=%d target=%llu graph=%llu revision=%llu from=%llu choice=%llu to=%llu.\n",
            (int)event.kind,(unsigned long long)player->dialogue_target,(unsigned long long)event.graph_id,
            (unsigned long long)event.revision,(unsigned long long)event.from_node,
            (unsigned long long)event.choice_id,(unsigned long long)event.to_node);
        fflush(stdout);
    }
    if (!henka_ui_dialogue_captures_input(player->active_dialogue))
    {
        player->active_dialogue=NULL;
        player->dialogue_target=HENKA_INVALID_SCENE_DOCUMENT_ID;
        player->dialogue_actor=HENKA_INVALID_SCENE_DOCUMENT_ID;
        henka_ui_set_visible(player->dialogue_ui,false);
    }
    return result;
}

static bool sandbox3d_project_player_has_dialogue(
    const sandbox3d_project_player* player,henka_scene_document_id target)
{
    for (size_t i=0U;i<player->dialogue_binding_count;++i)
        if (player->dialogue_bindings[i].document_id==target) return true;
    return false;
}

static henka_result sandbox3d_project_player_open_dialogue(
    sandbox3d_project_player* player,henka_scene_document_id target,henka_scene_document_id actor)
{
    for (size_t i=0U;i<player->dialogue_binding_count;++i)
    {
        if (player->dialogue_bindings[i].document_id!=target) continue;
        if (!player->dialogue_ui || player->active_dialogue) return HENKA_ERROR_INVALID_STATE;
        henka_dialogue_event event;
        henka_result result=henka_dialogue_start(player->dialogue_bindings[i].dialogue,&event);
        if (result==HENKA_SUCCESS)
        {
            player->active_dialogue=player->dialogue_bindings[i].dialogue;
            player->dialogue_target=target;
            player->dialogue_actor=actor;
            henka_ui_set_visible(player->dialogue_ui,true);
            result=sandbox3d_project_player_dialogue_event(player,event);
        }
        return result;
    }
    return HENKA_SUCCESS;
}

static void sandbox3d_project_player_draw_dialogue(henka_engine* engine,sandbox3d_project_player* player,
    int width,int height,bool cancel_pressed)
{
    henka_dialogue_event event={0};
    henka_result result=HENKA_SUCCESS;
    bool begun=false;
    if (width<=0 || height<=0) result=HENKA_ERROR_LIMIT;
    if (result==HENKA_SUCCESS) result=sandbox3d_project_player_sync_dialogue_font(engine,player);
    int native_width=0,native_height=0,content_width=0,content_height=0;
    henka_ui_frame_desc frame={0};
    if (result==HENKA_SUCCESS) result=henka_engine_get_window_size(engine,&native_width,&native_height);
    if (result==HENKA_SUCCESS) result=henka_engine_get_window_content_size(engine,&content_width,&content_height);
    if (result==HENKA_SUCCESS) result=henka_window_point_to_framebuffer_point(native_width,native_height,
        width,height,henka_input_get_mouse_position(engine),&frame.mouse_position);
    if (result==HENKA_SUCCESS)
    {
        frame.framebuffer_width=width;frame.framebuffer_height=height;
        frame.mouse_left_down=henka_input_is_mouse_button_down(engine,HENKA_MOUSE_BUTTON_LEFT);
        frame.mouse_left_pressed=henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_LEFT);
        frame.mouse_left_released=henka_input_was_mouse_button_released(engine,HENKA_MOUSE_BUTTON_LEFT);
        frame.navigation_up_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_UP) ||
            (henka_input_was_key_pressed(engine,HENKA_KEY_TAB) && henka_input_is_shift_down(engine));
        frame.navigation_down_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_DOWN) ||
            (henka_input_was_key_pressed(engine,HENKA_KEY_TAB) && !henka_input_is_shift_down(engine));
        frame.navigation_left_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_LEFT);
        frame.navigation_right_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_RIGHT);
        frame.navigation_enter_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_ENTER);
        henka_ui_set_visible(player->dialogue_ui,true);
        result=henka_ui_begin_frame(player->dialogue_ui,&frame);
        begun=result==HENKA_SUCCESS;
    }
    if (begun)
    {
        const float panel_width=fminf(960.0f,fmaxf(0.0f,(float)content_width-24.0f));
        const float panel_height=fminf(600.0f,fmaxf(0.0f,(float)content_height-24.0f));
        const henka_ui_rect bounds={((float)content_width-panel_width)*0.5f,
            ((float)content_height-panel_height)*0.5f,panel_width,panel_height};
        result=henka_ui_dialogue_draw(player->dialogue_ui,&player->dialogue_widget,
            player->active_dialogue,bounds,cancel_pressed,&event);
        const henka_result end=henka_ui_end_frame(player->dialogue_ui);
        if (result==HENKA_SUCCESS) result=end;
    }
    else if (cancel_pressed)
    {
        /* The widget's explicit cancel route precedes frame/layout checks.
         * Even a minimized or unusable renderer must not trap the player. */
        result=henka_ui_dialogue_draw(player->dialogue_ui,&player->dialogue_widget,
            player->active_dialogue,(henka_ui_rect){0},true,&event);
    }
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

static void sandbox3d_project_player_frame(henka_engine* engine, double elapsed, void* data)
{
    sandbox3d_project_player* player = data;
    henka_scene* scene = sandbox3d_game_authoring_get_play_scene(player->coordinator);
    henka_camera camera;
    henka_scene_document_id player_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    int width = 0, height = 0;
    const bool modal_at_start=henka_ui_dialogue_captures_input(player->active_dialogue);
    const bool escape_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE);
    /* The engine's post-update Escape fallback must not exit the player
     * after the modal consumes cancellation, including failed layout. */
    if (modal_at_start && escape_pressed)
        henka_input_consume_key_press(engine,HENKA_KEY_ESCAPE);
    const bool interaction_pressed=!player->check && !modal_at_start &&
        henka_input_action_was_pressed(engine,HENKA_INPUT_ACTION_INTERACT);
    /* In an opted-in project F resolves before movement this frame;
     * a simultaneous movement/look input cannot move the opening target
     * or leak into the modal. Legacy projects keep the existing order. */
    const bool dialogue_interaction_frame=interaction_pressed && player->dialogue_binding_count!=0U;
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
    if (escape_pressed && !modal_at_start)
    {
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
        if (player->result == HENKA_SUCCESS && !player->check && !modal_at_start && !dialogue_interaction_frame)
        {
            if (henka_input_is_mouse_button_down(engine, HENKA_MOUSE_BUTTON_RIGHT))
            {
                const henka_vec2 delta = henka_input_get_mouse_delta(engine);
                henka_camera_apply_mouse_look(&camera, -delta.x * g_default_mouse_look_sensitivity,
                    -delta.y * g_default_mouse_look_sensitivity);
            }
            if (player_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
                henka_camera_move_fly(&camera, engine, elapsed);
        }
        if (player->result == HENKA_SUCCESS) player->result = henka_scene_set_camera(scene, &camera);
    }
    if (player->result == HENKA_SUCCESS)
        player->result = sandbox3d_game_authoring_set_play_input_context(
            player->coordinator, modal_at_start?NULL:sandbox3d_query_game_authoring_input, engine, camera.position);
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
                sandbox3d_project_player_has_dialogue(player,target.document_id))
                player->result=sandbox3d_game_authoring_set_play_input_context(
                    player->coordinator,NULL,NULL,camera.position);
        }
        if (player->result==HENKA_SUCCESS)
            player->result = sandbox3d_game_authoring_interact(
                player->coordinator, ray, player_id, &target);
        if (sandbox3d_automation_input_is_owned())
        {
            printf("HENKA_AUTOMATION_DIAGNOSTIC project_player_interact result=%d eligibility=%d document_id=%llu camera=%.6g,%.6g,%.6g.\n",
                (int)player->result, (int)target.result, (unsigned long long)target.document_id,
                (double)camera.position.x, (double)camera.position.y, (double)camera.position.z);
            fflush(stdout);
        }
        if (player->result==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_AVAILABLE)
            player->result=sandbox3d_project_player_open_dialogue(player,target.document_id,player_id);
    }
    if (player->result==HENKA_SUCCESS && henka_ui_dialogue_captures_input(player->active_dialogue))
    {
        /* Capture is independent of presentation success. Neutral input
         * applies for the entire opening/closing frame, not only the UI
         * draw. Other world simulation/audio retain their existing clocks. */
        player->result=sandbox3d_game_authoring_set_play_input_context(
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
    if (player->result == HENKA_SUCCESS && sandbox3d_audio_runtime_is_output_available(player->audio))
    {
        henka_result audio = sandbox3d_audio_runtime_update_listener(player->audio, &camera);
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
    if (player->result != HENKA_SUCCESS) henka_engine_request_exit(engine);
    else player->submitted = true;
}

static int sandbox3d_run_project(const char* root, bool check)
{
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
    henka_result result = henka_engine_create(&config, &engine);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_game_authoring_open_project_with_engine(
            root, engine, &player.edit, &player.coordinator);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_project_player_setup_dialogue(engine,&player);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_audio_runtime_create(player.edit, &player.audio);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_game_authoring_set_audio_system(player.coordinator,
            sandbox3d_audio_runtime_get_system_if_available(player.audio));
    if (result == HENKA_SUCCESS)
        result = sandbox3d_game_authoring_set_audio_asset_manager(player.coordinator,
            henka_engine_get_asset_manager(engine));
    if (result == HENKA_SUCCESS)
        result = sandbox3d_game_authoring_start_play(player.coordinator);
    if (result == HENKA_SUCCESS)
        result = henka_engine_set_scene(engine, sandbox3d_game_authoring_get_play_scene(player.coordinator));
    if (result == HENKA_SUCCESS)
        result = henka_engine_set_viewport_shading_mode(engine, HENKA_VIEWPORT_SHADING_RENDERED);
    if (result == HENKA_SUCCESS) result = henka_engine_run(engine);
    if (result == HENKA_SUCCESS) result = player.result;
    if (result == HENKA_SUCCESS && check && !player.verified) result = HENKA_ERROR_INVALID_STATE;
    if (engine)
    {
        sandbox3d_project_player_release_dialogue(engine,&player);
        (void)henka_engine_set_scene(engine, NULL);
    }
    if (player.coordinator)
    {
        if (sandbox3d_game_authoring_get_play_scene(player.coordinator))
        {
            const henka_result stop = sandbox3d_game_authoring_stop_play(player.coordinator);
            if (result == HENKA_SUCCESS) result = stop;
        }
        sandbox3d_game_authoring_destroy(player.coordinator);
    }
    if (player.audio) sandbox3d_audio_runtime_destroy(player.audio);
    if (player.edit) henka_scene_destroy(player.edit);
    if (engine) henka_engine_destroy(engine);
    if (result != HENKA_SUCCESS)
        fprintf(stderr, "Project playback failed: %s\n", henka_result_to_string(result));
    return result == HENKA_SUCCESS ? 0 : 1;
}

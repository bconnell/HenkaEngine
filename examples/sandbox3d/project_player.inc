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
} sandbox3d_project_player;

static void sandbox3d_project_player_frame(henka_engine* engine, double elapsed, void* data)
{
    sandbox3d_project_player* player = data;
    henka_scene* scene = sandbox3d_game_authoring_get_play_scene(player->coordinator);
    henka_camera camera;
    int width = 0, height = 0;
    if (player->check && player->submitted)
    {
        henka_engine_diagnostics diagnostics;
        player->verified = henka_engine_get_diagnostics(engine, &diagnostics) == HENKA_SUCCESS &&
            diagnostics.viewport_shading_mode == HENKA_VIEWPORT_SHADING_RENDERED &&
            diagnostics.rendered_scene_draw_calls > 0U &&
            diagnostics.rendered_scene_budget_dropped_entities == 0U;
        henka_engine_request_exit(engine);
        return;
    }
    if (henka_input_was_key_pressed(engine, HENKA_KEY_ESCAPE))
    {
        henka_engine_request_exit(engine);
        return;
    }
    player->result = henka_scene_get_camera(scene, &camera);
    if (player->result == HENKA_SUCCESS)
        player->result = henka_engine_get_framebuffer_size(engine, &width, &height);
    if (player->result == HENKA_SUCCESS)
    {
        if (width <= 0 || height <= 0) return;
        henka_camera_set_aspect_ratio(&camera, (float)width / (float)height);
        if (!player->check)
        {
            if (henka_input_is_mouse_button_down(engine, HENKA_MOUSE_BUTTON_RIGHT))
            {
                const henka_vec2 delta = henka_input_get_mouse_delta(engine);
                henka_camera_apply_mouse_look(&camera, -delta.x * g_default_mouse_look_sensitivity,
                    -delta.y * g_default_mouse_look_sensitivity);
            }
            henka_camera_move_fly(&camera, engine, elapsed);
        }
        player->result = henka_scene_set_camera(scene, &camera);
    }
    if (player->result == HENKA_SUCCESS)
        player->result = sandbox3d_game_authoring_set_play_input_context(
            player->coordinator, sandbox3d_query_game_authoring_input, engine, camera.position);
    if (player->result == HENKA_SUCCESS && !player->check &&
        henka_input_action_was_pressed(engine, HENKA_INPUT_ACTION_INTERACT))
    {
        sandbox3d_play_interaction_target target;
        const henka_ray ray = {camera.position, henka_camera_get_forward(&camera)};
        player->result = sandbox3d_game_authoring_interact(
            player->coordinator, ray, HENKA_INVALID_SCENE_DOCUMENT_ID, &target);
    }
    if (player->result == HENKA_SUCCESS)
        player->result = player->check ? sandbox3d_game_authoring_tick_play(player->coordinator) :
            sandbox3d_game_authoring_advance_play(player->coordinator, elapsed);
    if (player->result == HENKA_SUCCESS && sandbox3d_audio_runtime_is_output_available(player->audio))
    {
        player->result = sandbox3d_audio_runtime_update_listener(player->audio, &camera);
        if (player->result == HENKA_SUCCESS)
            player->result = sandbox3d_audio_runtime_pump(player->audio, elapsed);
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
    if (engine) (void)henka_engine_set_scene(engine, NULL);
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

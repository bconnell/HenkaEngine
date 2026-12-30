/* The same table-modal camera, input-release and audio authority as pool.
 * Actual puck/paddle movement and score are owned by fixed Play ticks. */
static void sandbox3d_air_hockey_diagnostic(sandbox3d_project_player* p,const sandbox3d_air_hockey_view* v)
{
    if(!sandbox3d_automation_input_is_owned())return;
    const sandbox3d_air_hockey_view* old=&p->air_hockey_report;
    if(!p->air_hockey_diagnostic_valid||v->active!=old->active||v->player_score!=old->player_score||
        v->opponent_score!=old->opponent_score||
        hypotf(v->puck_position.x-old->puck_position.x,v->puck_position.z-old->puck_position.z)>.015f||
        hypotf(v->player_position.x-old->player_position.x,v->player_position.z-old->player_position.z)>.015f)
    {
        printf("HENKA_AUTOMATION_DIAGNOSTIC project_air_hockey active=%u player_score=%u opponent_score=%u puck=%.6f,%.6f paddle=%.6f,%.6f velocity=%.6f,%.6f.\n",
            v->active?1U:0U,v->player_score,v->opponent_score,
            (double)v->puck_position.x,(double)v->puck_position.z,
            (double)v->player_position.x,(double)v->player_position.z,
            (double)v->puck_velocity.x,(double)v->puck_velocity.y);
        fflush(stdout);p->air_hockey_report=*v;p->air_hockey_diagnostic_valid=true;
    }
}

static void sandbox3d_air_hockey_draw(henka_engine* engine,sandbox3d_project_player* p,
    const sandbox3d_air_hockey_view* view,int width,int height)
{
    if(!p->dialogue_ui||width<=0||height<=0)return;
    henka_result r=sandbox3d_project_player_sync_dialogue_font(engine,p);
    henka_vec2 logical={0};
    if(r==HENKA_SUCCESS)r=henka_ui_framebuffer_to_logical(p->dialogue_ui,
        (henka_vec2){(float)width,(float)height},&logical);
    if(r!=HENKA_SUCCESS)return;
    henka_ui_frame_desc frame={0};frame.framebuffer_width=width;frame.framebuffer_height=height;
    henka_ui_set_visible(p->dialogue_ui,true);
    r=henka_ui_begin_frame(p->dialogue_ui,&frame);if(r!=HENKA_SUCCESS)return;
    char player[24],opponent[24];(void)snprintf(player,sizeof player,"%u",view->player_score);
    (void)snprintf(opponent,sizeof opponent,"%u",view->opponent_score);
    const henka_ui_overlay_value rows[]={{"You",player},{"Opponent",opponent}};
    (void)henka_ui_overlay_values(p->dialogue_ui,(henka_ui_rect){8,8,logical.x-16,logical.y-80},rows,2U);
    if(logical.x>16.0f&&logical.y>72.0f)
        (void)henka_ui_overlay_hint(p->dialogue_ui,(henka_ui_rect){8,logical.y-70,logical.x-16,62},
            "Air hockey practice  |  Arrow keys move your paddle",
            "Hit the puck into the far goal  |  G: restart  Esc: leave");
    (void)henka_ui_end_frame(p->dialogue_ui);
}

static henka_result sandbox3d_air_hockey_open(sandbox3d_project_player* p,const henka_camera* camera,
    henka_ray ray,henka_scene_document_id actor)
{
    henka_result r=sandbox3d_game_authoring_air_hockey_open(p->coordinator,ray,actor);
    if(r!=HENKA_SUCCESS)return r;
    p->table_saved_camera=*camera;p->air_hockey_mode=true;
    p->air_hockey_input_release=true;p->air_hockey_diagnostic_valid=false;return HENKA_SUCCESS;
}

static henka_result sandbox3d_air_hockey_frame(henka_engine* engine,sandbox3d_project_player* p,
    henka_scene* scene,double elapsed)
{
    sandbox3d_air_hockey_view view={0};henka_scene_document_id actor=0;henka_vec3 eye={0};
    henka_result r=sandbox3d_game_authoring_air_hockey_get_view(p->coordinator,&view);
    if(r==HENKA_SUCCESS&&!view.active)r=HENKA_ERROR_INVALID_STATE;
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_get_player_eye(p->coordinator,&actor,&eye);
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_set_play_input_context(p->coordinator,NULL,NULL,eye);
    int width=0,height=0;if(r==HENKA_SUCCESS)r=henka_engine_get_framebuffer_size(engine,&width,&height);
    if(r!=HENKA_SUCCESS)return r;
    if(henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE))
    {
        henka_input_consume_key_press(engine,HENKA_KEY_ESCAPE);
        r=sandbox3d_game_authoring_air_hockey_close(p->coordinator);
        if(r!=HENKA_SUCCESS)return r;
        p->air_hockey_mode=false;p->table_exit_release=true;p->route_release_input=true;
        henka_camera camera=p->table_saved_camera;camera.position=eye;
        if(width>0&&height>0)henka_camera_set_aspect_ratio(&camera,(float)width/(float)height);
        r=henka_scene_set_camera(scene,&camera);
        if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_advance_play(p->coordinator,elapsed);
        if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_air_hockey_get_view(p->coordinator,&view);
        if(r==HENKA_SUCCESS)sandbox3d_air_hockey_diagnostic(p,&view);
        if(p->dialogue_ui)henka_ui_set_visible(p->dialogue_ui,false);
        if(r==HENKA_SUCCESS)sandbox3d_project_player_pump_audio(p,&camera,elapsed);
        return r==HENKA_SUCCESS?p->result:r;
    }
    if(p->air_hockey_input_release&&!sandbox3d_table_input_held(engine))p->air_hockey_input_release=false;
    henka_vec2 input={0};
    if(!p->air_hockey_input_release)
    {
        if(henka_input_was_key_pressed(engine,HENKA_KEY_G))
            r=sandbox3d_game_authoring_air_hockey_reset(p->coordinator);
        else
        {
            input.x=(henka_input_is_key_down(engine,HENKA_KEY_RIGHT)?1.f:0.f)-
                (henka_input_is_key_down(engine,HENKA_KEY_LEFT)?1.f:0.f);
            input.y=(henka_input_is_key_down(engine,HENKA_KEY_DOWN)?1.f:0.f)-
                (henka_input_is_key_down(engine,HENKA_KEY_UP)?1.f:0.f);
        }
    }
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_air_hockey_input(p->coordinator,input);
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_advance_play(p->coordinator,elapsed);
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_air_hockey_get_view(p->coordinator,&view);
    if(r!=HENKA_SUCCESS)return r;
    sandbox3d_air_hockey_diagnostic(p,&view);
    if(width<=0||height<=0)return HENKA_SUCCESS;
    henka_camera camera={0};
    r=sandbox3d_table_camera(view.table_center,view.table_half_extents,width,height,&camera);
    if(r==HENKA_SUCCESS)r=henka_scene_set_camera(scene,&camera);
    if(r==HENKA_SUCCESS)sandbox3d_air_hockey_draw(engine,p,&view,width,height);
    henka_camera listener=p->table_saved_camera;listener.position=eye;
    if(r==HENKA_SUCCESS)sandbox3d_project_player_pump_audio(p,&listener,elapsed);
    return r==HENKA_SUCCESS?p->result:r;
}

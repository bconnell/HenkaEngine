/* Native table practice: Tab selects a rod, arrows translate/rotate it,
 * Enter serves, G resets. The same modal camera and input ownership as
 * the other recreation activities; no authored player teleport. */
static void sandbox3d_foosball_diagnostic(sandbox3d_project_player* p,const sandbox3d_foosball_view* v)
{
    if(!sandbox3d_automation_input_is_owned())return;
    const sandbox3d_foosball_view* old=&p->foosball_report;const sandbox3d_foos_state* s=&v->state,*o=&old->state;
    if(!p->foosball_diagnostic_valid||v->active!=old->active||v->row!=old->row||
        s->scores[0]!=o->scores[0]||s->scores[1]!=o->scores[1]||s->awaiting_serve!=o->awaiting_serve||
        s->yielded!=o->yielded||hypotf(s->ball.position.x-o->ball.position.x,s->ball.position.z-o->ball.position.z)>.012f||
        fabsf(s->shifts[v->row]-o->shifts[v->row])>.004f||fabsf(s->angles[v->row]-o->angles[v->row])>.04f)
    {
        printf("HENKA_AUTOMATION_DIAGNOSTIC project_foosball active=%u row=%u awaiting_serve=%u yielded=%u score=%u,%u ball=%.6f,%.6f,%.6f velocity=%.6f,%.6f,%.6f rod=%.6f,%.6f.\n",
            v->active?1U:0U,v->row,s->awaiting_serve?1U:0U,s->yielded?1U:0U,s->scores[0],s->scores[1],
            (double)s->ball.position.x,(double)s->ball.position.y,(double)s->ball.position.z,
            (double)s->ball_velocity.x,(double)s->ball_velocity.y,(double)s->ball_velocity.z,
            (double)s->shifts[v->row],(double)s->angles[v->row]);
        fflush(stdout);p->foosball_report=*v;p->foosball_diagnostic_valid=true;
    }
}
static void sandbox3d_foosball_draw(henka_engine* engine,sandbox3d_project_player* p,
    const sandbox3d_foosball_view* v,int width,int height)
{
    if(!p->dialogue_ui||width<=0||height<=0)return;
    henka_result r=sandbox3d_project_player_sync_dialogue_font(engine,p);henka_vec2 logical={0};
    if(r==HENKA_SUCCESS)r=henka_ui_framebuffer_to_logical(p->dialogue_ui,(henka_vec2){(float)width,(float)height},&logical);
    if(r!=HENKA_SUCCESS)return;
    henka_ui_frame_desc frame={0};frame.framebuffer_width=width;frame.framebuffer_height=height;
    henka_ui_set_visible(p->dialogue_ui,true);
    r=henka_ui_begin_frame(p->dialogue_ui,&frame);if(r!=HENKA_SUCCESS)return;
    char near_score[24],far_score[24],rod[24];(void)snprintf(near_score,sizeof near_score,"%u",v->state.scores[0]);
    (void)snprintf(far_score,sizeof far_score,"%u",v->state.scores[1]);(void)snprintf(rod,sizeof rod,"%u / 8",v->row+1U);
    const henka_ui_overlay_value rows[]={{"Near goal",near_score},{"Far goal",far_score},{"Rod",rod}};
    (void)henka_ui_overlay_values(p->dialogue_ui,(henka_ui_rect){8,8,logical.x-16,logical.y-80},rows,3U);
    if(logical.x>16.f&&logical.y>72.f)
        (void)henka_ui_overlay_hint(p->dialogue_ui,(henka_ui_rect){8,logical.y-70,logical.x-16,62},
            v->state.awaiting_serve?"Enter: serve  |  Foosball practice":
                v->state.yielded?"Rod yielded to contact  |  Tab: select rod":"Tab: select rod  |  Left/Right: slide  Up/Down: rotate",
            "G: restart  |  Esc: leave  |  Play either side in practice");
    (void)henka_ui_end_frame(p->dialogue_ui);
}
static henka_result sandbox3d_foosball_open(sandbox3d_project_player* p,const henka_camera* camera,
    henka_ray ray,henka_scene_document_id actor)
{
    const henka_result result=sandbox3d_game_authoring_foosball_open(p->coordinator,ray,actor);
    if(result!=HENKA_SUCCESS)return result;
    p->table_saved_camera=*camera;p->foosball_mode=true;p->foosball_input_release=true;
    p->foosball_diagnostic_valid=false;return HENKA_SUCCESS;
}
static henka_result sandbox3d_foosball_frame(henka_engine* engine,sandbox3d_project_player* p,henka_scene* scene,double elapsed)
{
    sandbox3d_foosball_view view={0};henka_scene_document_id actor=0;henka_vec3 eye={0};
    henka_result r=sandbox3d_game_authoring_foosball_get_view(p->coordinator,&view);
    if(r==HENKA_SUCCESS&&!view.active)r=HENKA_ERROR_INVALID_STATE;
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_get_player_eye(p->coordinator,&actor,&eye);
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_set_play_input_context(p->coordinator,NULL,NULL,eye);
    int width=0,height=0;if(r==HENKA_SUCCESS)r=henka_engine_get_framebuffer_size(engine,&width,&height);
    if(r!=HENKA_SUCCESS)return r;
    if(henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE))
    {
        henka_input_consume_key_press(engine,HENKA_KEY_ESCAPE);
        r=sandbox3d_game_authoring_foosball_close(p->coordinator);if(r!=HENKA_SUCCESS)return r;
        p->foosball_mode=false;p->table_exit_release=true;p->route_release_input=true;
        henka_camera camera=p->table_saved_camera;camera.position=eye;
        if(width>0&&height>0)henka_camera_set_aspect_ratio(&camera,(float)width/(float)height);
        r=henka_scene_set_camera(scene,&camera);
        if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_advance_play(p->coordinator,elapsed);
        if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_foosball_get_view(p->coordinator,&view);
        if(r==HENKA_SUCCESS)sandbox3d_foosball_diagnostic(p,&view);
        if(p->dialogue_ui)henka_ui_set_visible(p->dialogue_ui,false);
        if(r==HENKA_SUCCESS)sandbox3d_project_player_pump_audio(p,&camera,elapsed);
        return r==HENKA_SUCCESS?p->result:r;
    }
    if(p->foosball_input_release&&!sandbox3d_table_input_held(engine))p->foosball_input_release=false;
    henka_vec2 input={0};unsigned row=view.row;
    if(!p->foosball_input_release)
    {
        if(henka_input_was_key_pressed(engine,HENKA_KEY_G))r=sandbox3d_game_authoring_foosball_reset(p->coordinator);
        else if(view.state.awaiting_serve&&henka_input_was_key_pressed(engine,HENKA_KEY_ENTER))
            r=sandbox3d_game_authoring_foosball_serve(p->coordinator);
        else
        {
            if(henka_input_was_key_pressed(engine,HENKA_KEY_TAB))row=(row+1U)%SANDBOX3D_FOOS_ROWS;
            input.x=(henka_input_is_key_down(engine,HENKA_KEY_RIGHT)?1.f:0.f)-(henka_input_is_key_down(engine,HENKA_KEY_LEFT)?1.f:0.f);
            input.y=(henka_input_is_key_down(engine,HENKA_KEY_DOWN)?1.f:0.f)-(henka_input_is_key_down(engine,HENKA_KEY_UP)?1.f:0.f);
        }
    }
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_foosball_input(p->coordinator,row,input);
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_advance_play(p->coordinator,elapsed);
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_foosball_get_view(p->coordinator,&view);
    if(r!=HENKA_SUCCESS)return r;
    sandbox3d_foosball_diagnostic(p,&view);
    if(width<=0||height<=0)return HENKA_SUCCESS;
    henka_camera camera={0};r=sandbox3d_table_camera(view.table_center,view.table_half_extents,width,height,&camera);
    if(r==HENKA_SUCCESS)r=henka_scene_set_camera(scene,&camera);
    if(r==HENKA_SUCCESS)sandbox3d_foosball_draw(engine,p,&view,width,height);
    henka_camera listener=p->table_saved_camera;listener.position=eye;
    if(r==HENKA_SUCCESS)sandbox3d_project_player_pump_audio(p,&listener,elapsed);
    return r==HENKA_SUCCESS?p->result:r;
}

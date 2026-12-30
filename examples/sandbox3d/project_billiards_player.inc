/* A native, manifest-opted-in table practice mode. The actor never teleports;
 * only the camera and frame-local input owner change. Authoritative scoring
 * and body mutation remain in the Play session. */
static bool sandbox3d_table_input_held(henka_engine* engine)
{
    const henka_key keys[]={HENKA_KEY_F,HENKA_KEY_ENTER,HENKA_KEY_R,HENKA_KEY_G,HENKA_KEY_LEFT,
        HENKA_KEY_RIGHT,HENKA_KEY_UP,HENKA_KEY_DOWN,HENKA_KEY_TAB};
    for(size_t i=0U;i<sizeof keys/sizeof keys[0];++i)
        if(henka_input_is_key_down(engine,keys[i]))return true;
    return false;
}

static henka_vec3 sandbox3d_pool_direction(const sandbox3d_project_player* player)
{
    return (henka_vec3){cosf(player->pool_aim),0.0f,sinf(player->pool_aim)};
}

static henka_result sandbox3d_table_camera(henka_vec3 center,henka_vec3 extents,
    int width,int height,henka_camera* out)
{
    if(!out||width<=0||height<=0)return HENKA_ERROR_INVALID_ARGUMENT;
    const float aspect=(float)width/(float)height;
    const float frame_height=2.0f*fmaxf(extents.z,extents.x/aspect)*1.32f;
    if(!isfinite(frame_height)||frame_height<=0.0f)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera candidate=henka_camera_create_orthographic(frame_height,aspect,.015f,50.0f);
    candidate.position=center;
    candidate.position.y+=fminf(extents.x,extents.z)*1.0f;
    if(!henka_camera_look_at_with_up(&candidate,center,(henka_vec3){0,0,-1}))
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out=candidate;return HENKA_SUCCESS;
}
static henka_result sandbox3d_pool_camera(const sandbox3d_billiards_view* view,
    int width,int height,henka_camera* out)
{
    return view?sandbox3d_table_camera(view->table_center,view->table_half_extents,width,height,out):
        HENKA_ERROR_INVALID_ARGUMENT;
}

static void sandbox3d_pool_draw(henka_engine* engine,sandbox3d_project_player* p,
    const sandbox3d_billiards_view* view,const henka_camera* camera,int width,int height)
{
    if(!p->dialogue_ui||width<=0||height<=0)return;
    henka_result result=sandbox3d_project_player_sync_dialogue_font(engine,p);
    henka_vec2 logical={0};
    if(result==HENKA_SUCCESS)result=henka_ui_framebuffer_to_logical(p->dialogue_ui,
        (henka_vec2){(float)width,(float)height},&logical);
    if(result!=HENKA_SUCCESS)return;
    henka_ui_frame_desc frame={0};frame.framebuffer_width=width;frame.framebuffer_height=height;
    henka_ui_set_visible(p->dialogue_ui,true);
    result=henka_ui_begin_frame(p->dialogue_ui,&frame);
    if(result!=HENKA_SUCCESS)return;
    char score[24],shots[24],power[24];
    unsigned count=0U;
    for(unsigned i=1U;i<SANDBOX3D_BILLIARDS_BALLS;++i)if(view->pocketed_mask&(UINT32_C(1)<<i))++count;
    (void)snprintf(score,sizeof score,"%u / 15",count);
    (void)snprintf(shots,sizeof shots,"%u",view->shots);
    (void)snprintf(power,sizeof power,"%u%%",p->pool_power_step*10U);
    const char* status=view->complete?"Rack cleared":view->moving?"Balls moving":
        view->scratch?(p->pool_spot_blocked?"Cue spot blocked":"Scratch - R to respot"):"Ready";
    const henka_ui_overlay_value rows[]={{"Pocketed",score},{"Shots",shots},{"Power",power},{"Status",status}};
    (void)henka_ui_overlay_values(p->dialogue_ui,(henka_ui_rect){8,8,logical.x-16,logical.y-80},
        rows,sizeof rows/sizeof rows[0]);
    if(view->ready)
    {
        const henka_vec3 d=sandbox3d_pool_direction(p);
        /* This is a direction marker, not a prediction of future collisions. */
        const float length=.5f*fminf(view->table_half_extents.x,view->table_half_extents.z);
        const henka_vec3 end={view->cue_position.x+d.x*length,view->cue_position.y,view->cue_position.z+d.z*length};
        henka_vec2 a,b,la,lb;
        if(henka_camera_world_to_screen(camera,width,height,view->cue_position,&a,NULL)==HENKA_SUCCESS &&
            henka_camera_world_to_screen(camera,width,height,end,&b,NULL)==HENKA_SUCCESS &&
            henka_ui_framebuffer_to_logical(p->dialogue_ui,a,&la)==HENKA_SUCCESS &&
            henka_ui_framebuffer_to_logical(p->dialogue_ui,b,&lb)==HENKA_SUCCESS)
            (void)henka_ui_overlay_line(p->dialogue_ui,la,lb,2.0f,(henka_vec4){.98f,.90f,.42f,1});
    }
    if(logical.x>16.0f&&logical.y>72.0f)
        (void)henka_ui_overlay_hint(p->dialogue_ui,(henka_ui_rect){8,logical.y-70,logical.x-16,62},
            "Billiards practice  |  Enter: shoot",
            "Left/Right: aim  Up/Down: power  R: respot  G: rack  Esc: leave");
    (void)henka_ui_end_frame(p->dialogue_ui);
}

static void sandbox3d_pool_diagnostic(sandbox3d_project_player* p,const sandbox3d_billiards_view* v)
{
    if(!sandbox3d_automation_input_is_owned())return;
    if(!p->pool_diagnostic_valid || v->active!=p->pool_report.active || v->shots!=p->pool_report.shots ||
        v->pocketed_mask!=p->pool_report.pocketed_mask || v->moving!=p->pool_report.moving ||
        v->scratch!=p->pool_report.scratch)
    {
        printf("HENKA_AUTOMATION_DIAGNOSTIC project_billiards active=%u ready=%u moving=%u pocketed=%u shots=%u scratches=%u cue=%.6f,%.6f,%.6f.\n",
            v->active?1U:0U,v->ready?1U:0U,v->moving?1U:0U,v->pocketed_mask,v->shots,v->scratches,
            (double)v->cue_position.x,(double)v->cue_position.y,(double)v->cue_position.z);
        fflush(stdout);p->pool_diagnostic_valid=true;p->pool_report=*v;
    }
}

static henka_result sandbox3d_pool_open(sandbox3d_project_player* p,const henka_camera* original,
    henka_ray ray,henka_scene_document_id actor)
{
    henka_result r=sandbox3d_game_authoring_billiards_open(p->coordinator,ray,actor);
    sandbox3d_billiards_view view={0};
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_billiards_get_view(p->coordinator,&view);
    if(r!=HENKA_SUCCESS)return r;
    p->table_saved_camera=*original;
    p->pool_mode=true;p->pool_input_release=true;p->pool_diagnostic_valid=false;
    p->pool_spot_blocked=false;p->pool_power_step=10;
    p->pool_aim=atan2f(view.initial_aim.z,view.initial_aim.x);
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_pool_frame(henka_engine* engine,sandbox3d_project_player* p,
    henka_scene* scene,double elapsed)
{
    sandbox3d_billiards_view view={0};
    henka_scene_document_id actor=0;
    henka_vec3 actual_eye={0};
    henka_result r=sandbox3d_game_authoring_billiards_get_view(p->coordinator,&view);
    if(r==HENKA_SUCCESS&&!view.active)r=HENKA_ERROR_INVALID_STATE;
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_get_player_eye(p->coordinator,&actor,&actual_eye);
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_set_play_input_context(p->coordinator,NULL,NULL,actual_eye);
    if(r!=HENKA_SUCCESS)return r;
    int width=0,height=0;
    r=henka_engine_get_framebuffer_size(engine,&width,&height);
    if(r!=HENKA_SUCCESS)return r;
    if(henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE))
    {
        /* Consume the engine's global Escape action; it cannot also exit
         * the episode. Restore the original orientation and the real eye. */
        henka_input_consume_key_press(engine,HENKA_KEY_ESCAPE);
        r=sandbox3d_game_authoring_billiards_close(p->coordinator);
        if(r!=HENKA_SUCCESS)return r;
        p->pool_mode=false;p->table_exit_release=true;p->route_release_input=true;
        henka_camera camera=p->table_saved_camera;camera.position=actual_eye;
        if(width>0&&height>0)henka_camera_set_aspect_ratio(&camera,(float)width/(float)height);
        r=henka_scene_set_camera(scene,&camera);
        if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_advance_play(p->coordinator,elapsed);
        if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_billiards_get_view(p->coordinator,&view);
        if(r==HENKA_SUCCESS)sandbox3d_pool_diagnostic(p,&view);
        if(p->dialogue_ui)henka_ui_set_visible(p->dialogue_ui,false);
        if(r==HENKA_SUCCESS)sandbox3d_project_player_pump_audio(p,&camera,elapsed);
        return r==HENKA_SUCCESS?p->result:r;
    }
    if(p->pool_input_release&&!sandbox3d_table_input_held(engine))p->pool_input_release=false;
    if(!p->pool_input_release)
    {
        const float angle_step=3.14159265358979323846f/36.0f;
        if(henka_input_was_key_pressed(engine,HENKA_KEY_LEFT))p->pool_aim-=angle_step;
        if(henka_input_was_key_pressed(engine,HENKA_KEY_RIGHT))p->pool_aim+=angle_step;
        p->pool_aim=remainderf(p->pool_aim,2.0f*3.14159265358979323846f);
        if(henka_input_was_key_pressed(engine,HENKA_KEY_UP)&&p->pool_power_step<10U)++p->pool_power_step;
        if(henka_input_was_key_pressed(engine,HENKA_KEY_DOWN)&&p->pool_power_step>1U)--p->pool_power_step;
        if(henka_input_was_key_pressed(engine,HENKA_KEY_G))
        {
            r=sandbox3d_game_authoring_billiards_new_rack(p->coordinator);
            if(r==HENKA_SUCCESS)
            {
                p->pool_aim=atan2f(view.initial_aim.z,view.initial_aim.x);
                p->pool_spot_blocked=false;p->pool_power_step=10;
            }
        }
        else if(henka_input_was_key_pressed(engine,HENKA_KEY_ENTER)&&view.ready)
            r=sandbox3d_game_authoring_billiards_shoot(p->coordinator,sandbox3d_pool_direction(p),
                (float)p->pool_power_step*.1f);
        if(r==HENKA_SUCCESS&&!henka_input_was_key_pressed(engine,HENKA_KEY_G)&&henka_input_was_key_pressed(engine,HENKA_KEY_R)&&view.scratch&&!view.moving)
        {
            r=sandbox3d_game_authoring_billiards_respot(p->coordinator);
            p->pool_spot_blocked=r==HENKA_ERROR_INVALID_STATE;
            if(p->pool_spot_blocked)r=HENKA_SUCCESS;
        }
    }
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_advance_play(p->coordinator,elapsed);
    if(r==HENKA_SUCCESS)r=sandbox3d_game_authoring_billiards_get_view(p->coordinator,&view);
    if(r!=HENKA_SUCCESS)return r;
    sandbox3d_pool_diagnostic(p,&view);
    if(width<=0||height<=0)return HENKA_SUCCESS;
    henka_camera camera;
    r=sandbox3d_pool_camera(&view,width,height,&camera);
    if(r==HENKA_SUCCESS)r=henka_scene_set_camera(scene,&camera);
    if(r==HENKA_SUCCESS)sandbox3d_pool_draw(engine,p,&view,&camera,width,height);
    /* The modal camera is overhead; sound listener uses the physical actor. */
    henka_camera listener=p->table_saved_camera;listener.position=actual_eye;
    if(r==HENKA_SUCCESS)sandbox3d_project_player_pump_audio(p,&listener,elapsed);
    return r==HENKA_SUCCESS?p->result:r;
}

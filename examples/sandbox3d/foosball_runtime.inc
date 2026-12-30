/* Native foosball shares Play's existing fixed clock, interaction authority,
 * linked-scene transforms, and typed local-state persistence. */
static bool sandbox3d_foosball_part(const sandbox3d_foosball_binding* b,henka_scene_document_id id)
{
    if(!b->table||!id||id==b->table)return false;
    for(size_t i=1U;i<SANDBOX3D_FOOS_BINDING_IDS;++i)
        if(sandbox3d_foosball_binding_id(b,i)==id)return i<8U||i>=10U;
    return false;
}
henka_result sandbox3d_foosball_validate_binding(const henka_scene_document* doc,const sandbox3d_foosball_binding* b)
{
    if(!doc||!b)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_document_interaction interaction={0};
    for(size_t i=0;i<SANDBOX3D_FOOS_BINDING_IDS;++i)
    {
        const henka_scene_document_id id=sandbox3d_foosball_binding_id(b,i);
        if(!id)return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t j=0;j<i;++j)if(id==sandbox3d_foosball_binding_id(b,j))return HENKA_ERROR_INVALID_ARGUMENT;
        henka_scene_document_object o;
        if(henka_scene_document_get_object(doc,id,&o)!=HENKA_SUCCESS||o.parent_id||o.physics.enabled||
            o.character_controller.enabled||o.behavior_count||o.hinged_door.enabled||
            o.interaction.proxy_parent_id)return HENKA_ERROR_INVALID_ARGUMENT;
        const bool goal=i==8U||i==9U;
        if(goal?(o.visible||o.renderer.enabled||o.interaction.enabled):(!o.visible||!o.renderer.enabled))
            return HENKA_ERROR_INVALID_ARGUMENT;
        if(i==0U){if(!o.interaction.enabled)return HENKA_ERROR_INVALID_ARGUMENT;interaction=o.interaction;}
        else if(o.interaction.enabled&&(o.interaction.max_distance!=interaction.max_distance||
            strcmp(o.interaction.prompt,interaction.prompt)))return HENKA_ERROR_INVALID_ARGUMENT;
        if(i<10U&&(fabsf(o.transform.rotation.x)>.00001f||fabsf(o.transform.rotation.y)>.00001f||
            fabsf(o.transform.rotation.z)>.00001f))return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}
henka_result sandbox3d_play_session_set_foosball(sandbox3d_play_session* s,const sandbox3d_foosball_binding* b)
{
    if(!s||s->state!=SANDBOX3D_PLAY_SESSION_STOPPED||s->foosball_binding.table)return HENKA_ERROR_INVALID_STATE;
    const henka_result result=sandbox3d_foosball_validate_binding(sandbox3d_scene_document_bridge_get_document(s->bridge),b);
    if(result==HENKA_SUCCESS)s->foosball_binding=*b;
    return result;
}
static void sandbox3d_foosball_retire(sandbox3d_play_session* s)
{
    if(!s)return;
    sandbox3d_foos_rules_destroy(&s->foosball.rules);s->foosball=(sandbox3d_play_foosball){0};
}

enum { FOOS_STATE_KEYS=4+2*SANDBOX3D_FOOS_BINDING_IDS+5+SANDBOX3D_FOOS_ROWS };
static henka_script_state_identity sandbox3d_foosball_identity(const sandbox3d_play_session* s)
{return (henka_script_state_identity){s->foosball_binding.table,UINT64_MAX};}
static henka_result sandbox3d_foosball_restore(sandbox3d_play_session* s)
{
    if(!s->script_state_store)return HENKA_SUCCESS;
    henka_script_state_value f[FOOS_STATE_KEYS]={0};size_t present=0;
    for(size_t i=0;i<FOOS_STATE_KEYS;++i)
    {
        bool exists=false;const henka_result result=henka_script_state_store_get(s->script_state_store,
            sandbox3d_foosball_identity(s),(uint32_t)i+1U,&f[i],&exists);
        if(result!=HENKA_SUCCESS)return result;
        if(exists)++present;
    }
    if(!present)return HENKA_SUCCESS;
    if(present!=FOOS_STATE_KEYS)return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<3U;++i)if(f[i].type!=HENKA_SCRIPT_STATE_VALUE_I32)return HENKA_ERROR_INVALID_ARGUMENT;
    if(f[0].as.i32!=1||f[1].as.i32<0||f[2].as.i32<0||f[3].type!=HENKA_SCRIPT_STATE_VALUE_BOOL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_foos_state state={0};state.scores[0]=(uint32_t)f[1].as.i32;state.scores[1]=(uint32_t)f[2].as.i32;
    state.awaiting_serve=f[3].as.boolean;size_t n=4;
    for(size_t i=0;i<SANDBOX3D_FOOS_BINDING_IDS;++i)
    {
        if(f[n].type!=HENKA_SCRIPT_STATE_VALUE_I32||f[n+1U].type!=HENKA_SCRIPT_STATE_VALUE_I32)
            return HENKA_ERROR_INVALID_ARGUMENT;
        uint32_t lo=0,hi=0;memcpy(&lo,&f[n++].as.i32,4U);memcpy(&hi,&f[n++].as.i32,4U);
        if((((uint64_t)hi<<32)|lo)!=sandbox3d_foosball_binding_id(&s->foosball_binding,i))return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for(size_t i=n;i<FOOS_STATE_KEYS;++i)if(f[i].type!=HENKA_SCRIPT_STATE_VALUE_VEC3)return HENKA_ERROR_INVALID_ARGUMENT;
    state.ball=henka_transform_identity();state.ball.position=f[n++].as.vec3;
    const henka_vec3 q=f[n++].as.vec3,w=f[n++].as.vec3;
    if(w.y!=0.f||w.z!=0.f)return HENKA_ERROR_INVALID_ARGUMENT;
    state.ball.rotation=(henka_quat){q.x,q.y,q.z,w.x};
    state.ball_velocity=f[n++].as.vec3;state.ball_angular=f[n++].as.vec3;
    for(size_t i=0;i<SANDBOX3D_FOOS_ROWS;++i)
    {
        const henka_vec3 v=f[n++].as.vec3;
        if(v.z!=0.f)return HENKA_ERROR_INVALID_ARGUMENT;
        state.shifts[i]=v.x;state.angles[i]=v.y;
    }
    const henka_result result=sandbox3d_foos_rules_restore(&s->foosball.rules,&state);
    if(result==HENKA_SUCCESS)s->foosball.dirty=true;
    return result;
}
static henka_result sandbox3d_foosball_save(sandbox3d_play_session* s)
{
    if(!s->script_state_store||!s->foosball.rules.world||!s->foosball.dirty)return HENKA_SUCCESS;
    sandbox3d_foos_state state;henka_result result=sandbox3d_foos_rules_get_state(&s->foosball.rules,&state);
    if(result!=HENKA_SUCCESS)return result;
    henka_script_state_value f[FOOS_STATE_KEYS]={0};size_t n=0;
    f[n++]=sandbox3d_air_state_word(1U);f[n++]=sandbox3d_air_state_word(state.scores[0]);f[n++]=sandbox3d_air_state_word(state.scores[1]);
    f[n++]=(henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_BOOL,.as.boolean=state.awaiting_serve};
    for(size_t i=0;i<SANDBOX3D_FOOS_BINDING_IDS;++i)
    {
        const uint64_t id=sandbox3d_foosball_binding_id(&s->foosball_binding,i);
        f[n++]=sandbox3d_air_state_word((uint32_t)id);f[n++]=sandbox3d_air_state_word((uint32_t)(id>>32));
    }
    f[n++]=sandbox3d_air_state_vec(state.ball.position);
    f[n++]=sandbox3d_air_state_vec((henka_vec3){state.ball.rotation.x,state.ball.rotation.y,state.ball.rotation.z});
    f[n++]=sandbox3d_air_state_vec((henka_vec3){state.ball.rotation.w,0,0});
    f[n++]=sandbox3d_air_state_vec(state.ball_velocity);f[n++]=sandbox3d_air_state_vec(state.ball_angular);
    for(size_t i=0;i<SANDBOX3D_FOOS_ROWS;++i)f[n++]=sandbox3d_air_state_vec((henka_vec3){state.shifts[i],state.angles[i],0});
    if(n!=FOOS_STATE_KEYS)return HENKA_ERROR_INVALID_STATE;
    henka_script_state_store* candidate=NULL;result=henka_script_state_store_clone(s->script_state_store,&candidate);
    for(size_t i=0;result==HENKA_SUCCESS&&i<n;++i)
        result=henka_script_state_store_set(candidate,sandbox3d_foosball_identity(s),(uint32_t)i+1U,f[i]);
    if(result==HENKA_SUCCESS)result=henka_script_state_store_commit_candidate(s->script_state_store,candidate);
    henka_script_state_store_destroy(candidate);return result;
}
static henka_result sandbox3d_foosball_bound(sandbox3d_play_session* s,henka_scene_document_id id,
    henka_bounds* bounds,sandbox3d_foos_actor* actor)
{
    henka_scene* scene=sandbox3d_scene_document_bridge_get_scene(s->bridge);
    const size_t i=sandbox3d_play_session_find_snapshot(s,id);
    if(i==SIZE_MAX||s->snapshots[i].body||s->snapshots[i].character_controller)return HENKA_ERROR_INVALID_STATE;
    henka_result result=henka_scene_get_entity_world_bounds(scene,s->snapshots[i].entity,bounds);
    if(result==HENKA_SUCCESS&&actor)
    {
        actor->entity=s->snapshots[i].entity;actor->initial=s->snapshots[i].transform;
        const henka_vec3 p=actor->initial.position;
        actor->half=(henka_vec3){fabsf(bounds->center.x-p.x)+bounds->extents.x,
            fabsf(bounds->center.y-p.y)+bounds->extents.y,fabsf(bounds->center.z-p.z)+bounds->extents.z};
    }
    return result;
}
static henka_result sandbox3d_foosball_prepare(sandbox3d_play_session* s)
{
    if(!s->foosball_binding.table)return HENKA_SUCCESS;
    sandbox3d_foosball_retire(s);sandbox3d_foos_layout l={0};
    l.scene=sandbox3d_scene_document_bridge_get_scene(s->bridge);
    const sandbox3d_foosball_binding* b=&s->foosball_binding;
    henka_result result=sandbox3d_foosball_bound(s,b->table,&l.boxes[0],NULL);
    if(result==HENKA_SUCCESS)
    {
        l.surface=l.boxes[0].center;l.surface.y+=l.boxes[0].extents.y;
        l.half=(henka_vec2){l.boxes[0].extents.x,l.boxes[0].extents.z};
    }
    for(size_t i=0;i<8U&&result==HENKA_SUCCESS;++i)
        result=sandbox3d_foosball_bound(s,b->boxes[i],&l.boxes[i+1U],NULL);
    henka_bounds bounds={0};
    if(result==HENKA_SUCCESS)result=sandbox3d_foosball_bound(s,b->ball,&bounds,&l.ball);
    if(result==HENKA_SUCCESS){l.radius=l.ball.half.x;l.mass=.022f;}
    for(size_t i=0;i<SANDBOX3D_FOOS_ACTORS&&result==HENKA_SUCCESS;++i)
        result=sandbox3d_foosball_bound(s,b->actors[i],&bounds,&l.actors[i]);
    if(result==HENKA_SUCCESS)result=sandbox3d_foos_rules_create(&l,&s->foosball.rules);
    if(result==HENKA_SUCCESS)result=sandbox3d_foosball_restore(s);
    if(result!=HENKA_SUCCESS)sandbox3d_foosball_retire(s);
    return result;
}
static henka_result sandbox3d_foosball_observe(sandbox3d_play_session* s)
{
    if(!s->foosball.active)return HENKA_SUCCESS;
    const henka_result result=sandbox3d_foos_rules_tick(&s->foosball.rules,s->foosball.row,s->foosball.input);
    if(result==HENKA_SUCCESS)s->foosball.dirty=true;
    return result;
}
henka_result sandbox3d_play_session_foosball_open(sandbox3d_play_session* s,henka_ray ray,henka_scene_document_id actor)
{
    if(!s||!s->foosball.rules.world||s->foosball.active||s->billiards.active||s->air_hockey.active||
        s->state!=SANDBOX3D_PLAY_SESSION_RUNNING||!actor||
        (s->player_controller_id&&actor!=s->player_controller_id))return HENKA_ERROR_INVALID_STATE;
    sandbox3d_play_interaction_target target={0};henka_result result=sandbox3d_play_session_query_interaction(s,ray,actor,&target);
    if(result==HENKA_SUCCESS&&(target.result!=HENKA_INTERACTION_RESULT_AVAILABLE||target.document_id!=s->foosball_binding.table))
        result=HENKA_ERROR_INVALID_ARGUMENT;
    if(result==HENKA_SUCCESS){s->foosball.active=true;s->foosball.row=3U;s->foosball.input=(henka_vec2){0};}
    return result;
}
henka_result sandbox3d_play_session_foosball_close(sandbox3d_play_session* s)
{
    if(!s||!s->foosball.active)return HENKA_ERROR_INVALID_STATE;
    s->foosball.active=false;s->foosball.input=(henka_vec2){0};return HENKA_SUCCESS;
}
henka_result sandbox3d_play_session_foosball_input(sandbox3d_play_session* s,unsigned row,henka_vec2 d)
{
    if(!s||!s->foosball.active||row>=SANDBOX3D_FOOS_ROWS||!isfinite(d.x)||!isfinite(d.y)||
        fabsf(d.x)>1.f||fabsf(d.y)>1.f)return HENKA_ERROR_INVALID_ARGUMENT;
    s->foosball.row=row;s->foosball.input=d;return HENKA_SUCCESS;
}
henka_result sandbox3d_play_session_foosball_serve(sandbox3d_play_session* s)
{
    if(!s||!s->foosball.active)return HENKA_ERROR_INVALID_STATE;
    const henka_result result=sandbox3d_foos_rules_serve(&s->foosball.rules);
    if(result==HENKA_SUCCESS)s->foosball.dirty=true;
    return result;
}
henka_result sandbox3d_play_session_foosball_reset(sandbox3d_play_session* s)
{
    if(!s||!s->foosball.active)return HENKA_ERROR_INVALID_STATE;
    const henka_result result=sandbox3d_foos_rules_reset(&s->foosball.rules);
    if(result==HENKA_SUCCESS){s->foosball.dirty=true;s->foosball.input=(henka_vec2){0};}
    return result;
}
henka_result sandbox3d_play_session_foosball_get_view(const sandbox3d_play_session* s,sandbox3d_foosball_view* out)
{
    if(!s||!out||!s->foosball.rules.world)return HENKA_ERROR_INVALID_STATE;
    const sandbox3d_foos_layout* l=&s->foosball.rules.layout;
    sandbox3d_foosball_view v={.active=s->foosball.active,.row=s->foosball.row,
        .table_center=l->surface,.table_half_extents=l->boxes[0].extents};
    const henka_result result=sandbox3d_foos_rules_get_state(&s->foosball.rules,&v.state);
    if(result==HENKA_SUCCESS)*out=v;
    return result;
}

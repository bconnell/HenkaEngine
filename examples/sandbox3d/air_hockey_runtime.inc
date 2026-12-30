/* Private to Play; uses the shared planar solver and the existing scene
 * state transaction. No separate physics state or frame-clock authority. */
static bool sandbox3d_air_hockey_binding_ids(const sandbox3d_air_hockey_binding* b)
{
    if(!b||!b->table)return false;
    for(size_t i=0;i<SANDBOX3D_AIR_HOCKEY_BODIES;++i)
    {
        if(!b->bodies[i]||b->bodies[i]==b->table)return false;
        for(size_t j=0;j<i;++j)if(b->bodies[i]==b->bodies[j])return false;
    }
    return true;
}

henka_result sandbox3d_air_hockey_validate_binding(const henka_scene_document* doc,
    const sandbox3d_air_hockey_binding* b)
{
    if(!doc||!sandbox3d_air_hockey_binding_ids(b))return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_document_object object={0};
    if(henka_scene_document_get_object(doc,b->table,&object)!=HENKA_SUCCESS||
        !object.interaction.enabled||object.interaction.proxy_parent_id||!object.visible||!object.renderer.enabled||object.behavior_count||
        object.parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID||object.physics.enabled||object.hinged_door.enabled||
        fabsf(object.transform.rotation.x)>.00001f||fabsf(object.transform.rotation.y)>.00001f||
        fabsf(object.transform.rotation.z)>.00001f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_scene_document_interaction table_interaction=object.interaction;
    for(size_t i=0;i<SANDBOX3D_AIR_HOCKEY_BODIES;++i)
    {
        if(henka_scene_document_get_object(doc,b->bodies[i],&object)!=HENKA_SUCCESS||
            object.behavior_count||object.physics.enabled||object.interaction.proxy_parent_id||object.hinged_door.enabled||
            (object.interaction.enabled&&(i>=9U||object.interaction.max_distance!=table_interaction.max_distance||
                strcmp(object.interaction.prompt,table_interaction.prompt)))||
            object.parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID||
            (i<9U&&(!object.visible||!object.renderer.enabled))||
            (i>=9U&&(object.visible||object.renderer.enabled)))
            return HENKA_ERROR_INVALID_ARGUMENT;
        /* An independently authored rotating/tilted box could define a
         * different planar rail than its AABB. Admit axis-aligned objects;
         * the runtime publishes only the moving discs' yaw. */
        if(!isfinite(object.transform.rotation.x)||!isfinite(object.transform.rotation.y)||
            !isfinite(object.transform.rotation.z)||!isfinite(object.transform.rotation.w)||
            fabsf(object.transform.rotation.x)>.00001f||fabsf(object.transform.rotation.y)>.00001f||
            fabsf(object.transform.rotation.z)>.00001f||fabsf(fabsf(object.transform.rotation.w)-1.f)>.00001f)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_air_hockey(sandbox3d_play_session* s,
    const sandbox3d_air_hockey_binding* b)
{
    if(!s)return HENKA_ERROR_INVALID_ARGUMENT;
    if(s->state!=SANDBOX3D_PLAY_SESSION_STOPPED||s->air_hockey_binding.table)return HENKA_ERROR_INVALID_STATE;
    const henka_result result=sandbox3d_air_hockey_validate_binding(sandbox3d_scene_document_bridge_get_document(s->bridge),b);
    if(result==HENKA_SUCCESS)s->air_hockey_binding=*b;
    return result;
}

static void sandbox3d_air_hockey_retire(sandbox3d_play_session* s)
{
    if(!s)return;
    sandbox3d_air_hockey_rules_destroy(&s->air_hockey.rules);
    s->air_hockey=(sandbox3d_play_air_hockey){0};
}

static henka_result sandbox3d_air_hockey_publish(sandbox3d_play_session* s,henka_world2d* world)
{
    sandbox3d_play_air_hockey* a=&s->air_hockey;
    henka_scene* scene=sandbox3d_scene_document_bridge_get_scene(s->bridge);
    henka_scene_entity_transform_update updates[3]={0};
    for(size_t i=0;i<3U;++i)
    {
        const henka_world2d_body* body=sandbox3d_air_hockey_rules_body(world,s->air_hockey_binding.bodies[i]);
        if(!body)return HENKA_ERROR_INVALID_STATE;
        updates[i]=(henka_scene_entity_transform_update){scene,a->movers[i],a->initial[i]};
        updates[i].transform.position.x=a->center.x+body->position.x/SANDBOX3D_AIR_HOCKEY_UNITS_PER_METRE;
        updates[i].transform.position.z=a->center.z+body->position.y/SANDBOX3D_AIR_HOCKEY_UNITS_PER_METRE;
        updates[i].transform.rotation=henka_quat_multiply(
            henka_quat_from_axis_angle((henka_vec3){0,1,0},-body->angle),a->initial[i].rotation);
    }
    return henka_scene_apply_entity_transform_updates(updates,3U);
}

enum { AIR_STATE_KEYS=3+2*(1+SANDBOX3D_AIR_HOCKEY_BODIES)+2*SANDBOX3D_AIR_HOCKEY_MOVERS };
static henka_script_state_identity sandbox3d_air_hockey_identity(const sandbox3d_play_session* s)
{return (henka_script_state_identity){s->air_hockey_binding.table,UINT64_MAX};}

static henka_script_state_value sandbox3d_air_state_word(uint32_t bits)
{
    henka_script_state_value v={.type=HENKA_SCRIPT_STATE_VALUE_I32};
    memcpy(&v.as.i32,&bits,sizeof bits);return v;
}
static henka_script_state_value sandbox3d_air_state_vec(henka_vec3 value)
{return (henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_VEC3,.as.vec3=value};}
static uint64_t sandbox3d_air_state_id(const sandbox3d_air_hockey_binding* b,size_t i)
{return i?b->bodies[i-1U]:b->table;}

static henka_result sandbox3d_air_hockey_restore(sandbox3d_play_session* s)
{
    sandbox3d_play_air_hockey* a=&s->air_hockey;
    if(!s->script_state_store)return HENKA_SUCCESS;
    const henka_script_state_identity id=sandbox3d_air_hockey_identity(s);
    henka_script_state_value fields[AIR_STATE_KEYS]={0};
    size_t present_count=0;
    for(size_t i=0;i<AIR_STATE_KEYS;++i)
    {
        bool present=false;
        const henka_result r=henka_script_state_store_get(s->script_state_store,id,(uint32_t)i+1U,&fields[i],&present);
        if(r!=HENKA_SUCCESS)return r;
        if(present)++present_count;
    }
    if(!present_count)return HENKA_SUCCESS;
    if(present_count!=AIR_STATE_KEYS)return HENKA_ERROR_INVALID_ARGUMENT;
    size_t n=0;
    for(size_t i=0;i<3U;++i)if(fields[i].type!=HENKA_SCRIPT_STATE_VALUE_I32)return HENKA_ERROR_INVALID_ARGUMENT;
    if(fields[n++].as.i32!=1||fields[1].as.i32<0||fields[2].as.i32<0)return HENKA_ERROR_INVALID_ARGUMENT;
    const uint32_t player=(uint32_t)fields[n++].as.i32,opponent=(uint32_t)fields[n++].as.i32;
    for(size_t i=0;i<=SANDBOX3D_AIR_HOCKEY_BODIES;++i)
    {
        if(fields[n].type!=HENKA_SCRIPT_STATE_VALUE_I32||fields[n+1U].type!=HENKA_SCRIPT_STATE_VALUE_I32)return HENKA_ERROR_INVALID_ARGUMENT;
        uint32_t low=0,high=0;memcpy(&low,&fields[n++].as.i32,4U);memcpy(&high,&fields[n++].as.i32,4U);
        if((((uint64_t)high<<32)|low)!=sandbox3d_air_state_id(&s->air_hockey_binding,i))return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *a->rules.candidate=*a->rules.world;
    for(size_t i=0;i<3U;++i)
    {
        if(fields[n].type!=HENKA_SCRIPT_STATE_VALUE_VEC3||fields[n+1U].type!=HENKA_SCRIPT_STATE_VALUE_VEC3)return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_vec3 pose=fields[n++].as.vec3,velocity=fields[n++].as.vec3;
        henka_world2d_body* body=sandbox3d_air_hockey_rules_body(a->rules.candidate,a->rules.layout.ids[i]);
        if(!body||!isfinite(pose.x)||!isfinite(pose.y)||!isfinite(pose.z)||
            !isfinite(velocity.x)||!isfinite(velocity.y)||!isfinite(velocity.z))return HENKA_ERROR_INVALID_ARGUMENT;
        const float u=SANDBOX3D_AIR_HOCKEY_UNITS_PER_METRE;
        const float xmax=(a->rules.layout.half.x-(i?a->rules.layout.radius[i]:-a->rules.layout.radius[i]))*u;
        const float ymax=(a->rules.layout.half.y-(i?a->rules.layout.radius[i]:0))*u;
        if(fabsf(pose.x)>xmax+.01f||fabsf(pose.y)>ymax+.01f||
            (i==1U&&pose.y+0.01f<a->rules.layout.radius[i]*u)||
            (i==2U&&pose.y-0.01f>-a->rules.layout.radius[i]*u)||
            (i&&fabsf(pose.z)>.0001f))return HENKA_ERROR_INVALID_ARGUMENT;
        body->position=(henka_vec2){pose.x,pose.y};body->angle=pose.z;
        body->velocity=(henka_vec2){velocity.x,velocity.y};body->angular_velocity=velocity.z;
    }
    henka_result result=henka_world2d_validate(a->rules.candidate,&a->rules.config);
    if(result==HENKA_SUCCESS)result=sandbox3d_air_hockey_publish(s,a->rules.candidate);
    if(result==HENKA_SUCCESS)
    {
        a->rules.pending_player_score=player;a->rules.pending_opponent_score=opponent;a->rules.prepared=true;
        sandbox3d_air_hockey_rules_commit(&a->rules);a->dirty=true;
    }
    return result;
}

static henka_result sandbox3d_air_hockey_save(sandbox3d_play_session* s)
{
    sandbox3d_play_air_hockey* a=&s->air_hockey;
    if(!a->rules.world||!a->dirty||!s->script_state_store)return HENKA_SUCCESS;
    henka_script_state_value f[AIR_STATE_KEYS]={0};size_t n=0;
    f[n++]=sandbox3d_air_state_word(1U);f[n++]=sandbox3d_air_state_word(a->rules.player_score);
    f[n++]=sandbox3d_air_state_word(a->rules.opponent_score);
    for(size_t i=0;i<=SANDBOX3D_AIR_HOCKEY_BODIES;++i)
    {
        const uint64_t id=sandbox3d_air_state_id(&s->air_hockey_binding,i);
        f[n++]=sandbox3d_air_state_word((uint32_t)id);
        f[n++]=sandbox3d_air_state_word((uint32_t)(id>>32));
    }
    for(size_t i=0;i<3U;++i)
    {
        const henka_world2d_body* body=sandbox3d_air_hockey_rules_body(a->rules.world,a->rules.layout.ids[i]);
        if(!body)return HENKA_ERROR_INVALID_STATE;
        f[n++]=sandbox3d_air_state_vec((henka_vec3){body->position.x,body->position.y,body->angle});
        f[n++]=sandbox3d_air_state_vec((henka_vec3){body->velocity.x,body->velocity.y,body->angular_velocity});
    }
    if(n!=AIR_STATE_KEYS)return HENKA_ERROR_INVALID_STATE;
    henka_script_state_store* stage=NULL;henka_result r=henka_script_state_store_clone(s->script_state_store,&stage);
    for(size_t i=0;r==HENKA_SUCCESS&&i<n;++i)
        r=henka_script_state_store_set(stage,sandbox3d_air_hockey_identity(s),(uint32_t)i+1U,f[i]);
    if(r==HENKA_SUCCESS)r=henka_script_state_store_commit_candidate(s->script_state_store,stage);
    henka_script_state_store_destroy(stage);return r;
}

/* Keep all opted-in native games in the same state transaction. */
static henka_result sandbox3d_save_native_recreation(sandbox3d_play_session* s)
{
    if(!s->script_state_store)return HENKA_SUCCESS;
    const bool foos=s->foosball.rules.world&&s->foosball.dirty;
    if(!foos)
    {
        if(!s->air_hockey.rules.world||!s->air_hockey.dirty)return sandbox3d_billiards_save(s);
        if(!s->billiards_binding.table)return sandbox3d_air_hockey_save(s);
    }
    henka_script_state_store* live=s->script_state_store,*candidate=NULL;
    henka_result result=henka_script_state_store_clone(live,&candidate);
    if(result==HENKA_SUCCESS)
    {
        s->script_state_store=candidate;
        result=sandbox3d_billiards_save(s);
        if(result==HENKA_SUCCESS)result=sandbox3d_air_hockey_save(s);
        if(result==HENKA_SUCCESS)result=sandbox3d_foosball_save(s);
        s->script_state_store=live;
        if(result==HENKA_SUCCESS)result=henka_script_state_store_commit_candidate(live,candidate);
    }
    henka_script_state_store_destroy(candidate);return result;
}

static henka_result sandbox3d_air_hockey_prepare(sandbox3d_play_session* s)
{
    if(!s->air_hockey_binding.table)return HENKA_SUCCESS;
    sandbox3d_air_hockey_retire(s);
    sandbox3d_play_air_hockey* a=&s->air_hockey;
    henka_scene* scene=sandbox3d_scene_document_bridge_get_scene(s->bridge);
    const size_t at=sandbox3d_play_session_find_snapshot(s,s->air_hockey_binding.table);
    if(at==SIZE_MAX)return HENKA_ERROR_INVALID_STATE;
    henka_bounds table={0};henka_result r=henka_scene_get_entity_world_bounds(scene,s->snapshots[at].entity,&table);
    if(r!=HENKA_SUCCESS)return r;
    a->center=table.center;a->center.y+=table.extents.y;
    a->half=table.extents;
    sandbox3d_air_hockey_layout layout={0};layout.half=(henka_vec2){table.extents.x,table.extents.z};
    for(size_t i=0;i<SANDBOX3D_AIR_HOCKEY_BODIES;++i)
    {
        const henka_scene_document_id id=s->air_hockey_binding.bodies[i];
        const size_t k=sandbox3d_play_session_find_snapshot(s,id);
        if(k==SIZE_MAX||s->snapshots[k].body||s->snapshots[k].character_controller)return HENKA_ERROR_INVALID_STATE;
        henka_bounds bounds={0};
        r=henka_scene_get_entity_world_bounds(scene,s->snapshots[k].entity,&bounds);
        if(r!=HENKA_SUCCESS)return r;
        layout.ids[i]=id;layout.center[i]=(henka_vec2){bounds.center.x-a->center.x,bounds.center.z-a->center.z};
        if(i<3U)
        {
            if(!isfinite(bounds.extents.x)||fabsf(bounds.extents.x-bounds.extents.z)>.001f||
                fabsf(bounds.center.y-bounds.extents.y-a->center.y)>.003f)return HENKA_ERROR_INVALID_ARGUMENT;
            a->movers[i]=s->snapshots[k].entity;a->initial[i]=s->snapshots[k].transform;
            if(fabsf(bounds.center.x-a->initial[i].position.x)>.001f||
                fabsf(bounds.center.z-a->initial[i].position.z)>.001f)return HENKA_ERROR_INVALID_ARGUMENT;
            layout.radius[i]=bounds.extents.x;
        }
        else layout.box_half[i-3U]=(henka_vec2){bounds.extents.x,bounds.extents.z};
    }
    r=sandbox3d_air_hockey_rules_create(&layout,&a->rules);
    if(r==HENKA_SUCCESS)r=sandbox3d_air_hockey_restore(s);
    return r;
}

static henka_result sandbox3d_air_hockey_observe(sandbox3d_play_session* s)
{
    sandbox3d_play_air_hockey* a=&s->air_hockey;
    if(!a->active)return HENKA_SUCCESS;
    henka_result r=sandbox3d_air_hockey_rules_prepare_tick(&a->rules,a->direction);
    if(r==HENKA_SUCCESS)r=sandbox3d_air_hockey_publish(s,a->rules.candidate);
    if(r==HENKA_SUCCESS){sandbox3d_air_hockey_rules_commit(&a->rules);a->dirty=true;}
    else sandbox3d_air_hockey_rules_discard(&a->rules);
    return r;
}

henka_result sandbox3d_play_session_air_hockey_get_view(const sandbox3d_play_session* s,sandbox3d_air_hockey_view* out)
{
    if(!s||!out||!s->air_hockey.rules.world)return HENKA_ERROR_INVALID_STATE;
    const sandbox3d_play_air_hockey* a=&s->air_hockey;
    sandbox3d_air_hockey_view v={.active=a->active,.player_score=a->rules.player_score,
        .opponent_score=a->rules.opponent_score,.table_center=a->center,.table_half_extents=a->half};
    henka_vec3* pos[3]={&v.puck_position,&v.player_position,&v.opponent_position};
    for(size_t i=0;i<3;++i)
    {
        const henka_world2d_body* b=sandbox3d_air_hockey_rules_body(a->rules.world,a->rules.layout.ids[i]);
        if(!b)return HENKA_ERROR_INVALID_STATE;
        *pos[i]=(henka_vec3){a->center.x+b->position.x/SANDBOX3D_AIR_HOCKEY_UNITS_PER_METRE,
            a->initial[i].position.y,a->center.z+b->position.y/SANDBOX3D_AIR_HOCKEY_UNITS_PER_METRE};
        if(!i)v.puck_velocity=(henka_vec2){b->velocity.x/SANDBOX3D_AIR_HOCKEY_UNITS_PER_METRE,b->velocity.y/SANDBOX3D_AIR_HOCKEY_UNITS_PER_METRE};
    }
    *out=v;return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_air_hockey_open(sandbox3d_play_session* s,henka_ray ray,henka_scene_document_id actor)
{
    if(!s||!s->air_hockey.rules.world||s->air_hockey.active||s->billiards.active||s->foosball.active||
        s->state!=SANDBOX3D_PLAY_SESSION_RUNNING||!actor||
        (s->player_controller_id&&actor!=s->player_controller_id))return HENKA_ERROR_INVALID_STATE;
    sandbox3d_play_interaction_target target={0};
    henka_result r=sandbox3d_play_session_query_interaction(s,ray,actor,&target);
    if(r==HENKA_SUCCESS&&(target.result!=HENKA_INTERACTION_RESULT_AVAILABLE||
        target.document_id!=s->air_hockey_binding.table))r=HENKA_ERROR_INVALID_ARGUMENT;
    if(r==HENKA_SUCCESS){s->air_hockey.active=true;s->air_hockey.direction=(henka_vec2){0};}
    return r;
}

henka_result sandbox3d_play_session_air_hockey_close(sandbox3d_play_session* s)
{
    if(!s||!s->air_hockey.active)return HENKA_ERROR_INVALID_STATE;
    s->air_hockey.active=false;s->air_hockey.direction=(henka_vec2){0};return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_air_hockey_input(sandbox3d_play_session* s,henka_vec2 d)
{
    if(!s||!s->air_hockey.active||!isfinite(d.x)||!isfinite(d.y)||fabsf(d.x)>1||fabsf(d.y)>1)
        return HENKA_ERROR_INVALID_ARGUMENT;
    s->air_hockey.direction=d;return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_air_hockey_reset(sandbox3d_play_session* s)
{
    if(!s||!s->air_hockey.active)return HENKA_ERROR_INVALID_STATE;
    sandbox3d_play_air_hockey* a=&s->air_hockey;
    henka_result r=sandbox3d_air_hockey_rules_prepare_reset(&a->rules);
    if(r==HENKA_SUCCESS)r=sandbox3d_air_hockey_publish(s,a->rules.candidate);
    if(r==HENKA_SUCCESS){sandbox3d_air_hockey_rules_commit(&a->rules);a->dirty=true;a->direction=(henka_vec2){0};}
    else sandbox3d_air_hockey_rules_discard(&a->rules);
    return r;
}

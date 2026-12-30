/* Native billiards is a consumer of the existing Play snapshot and physics
 * authority. It never creates duplicate world bodies or mutates Edit. */
static bool sandbox3d_billiards_ids_valid(const sandbox3d_billiards_binding* binding)
{
    if (!binding) return false;
    henka_scene_document_id ids[2U+SANDBOX3D_BILLIARDS_BALLS+SANDBOX3D_BILLIARDS_POCKETS];
    size_t n=0U;
    ids[n++]=binding->table;ids[n++]=binding->surface;
    for(size_t i=0U;i<SANDBOX3D_BILLIARDS_BALLS;++i)ids[n++]=binding->balls[i];
    for(size_t i=0U;i<SANDBOX3D_BILLIARDS_POCKETS;++i)ids[n++]=binding->pockets[i];
    for(size_t i=0U;i<n;++i)
    {
        if(!ids[i])return false;
        for(size_t j=0U;j<i;++j)if(ids[i]==ids[j])return false;
    }
    return true;
}

static bool sandbox3d_billiards_sphere_authored(const henka_scene_document_object* o)
{
    return o->physics.enabled && !o->physics.is_trigger &&
        o->physics.body_type==HENKA_PHYSICS_BODY_DYNAMIC &&
        o->physics.shape==HENKA_PHYSICS_SHAPE_SPHERE &&
        o->physics.sphere_radius>0.0f && o->physics.mass>0.0f && !o->behavior_count &&
        o->parent_id==HENKA_INVALID_SCENE_DOCUMENT_ID &&
        o->transform.scale.x==1.0f && o->transform.scale.y==1.0f && o->transform.scale.z==1.0f &&
        o->physics.collider_offset.x==0.0f && o->physics.collider_offset.y==0.0f &&
        o->physics.collider_offset.z==0.0f;
}

henka_result sandbox3d_billiards_validate_binding(const henka_scene_document* doc,
    const sandbox3d_billiards_binding* binding)
{
    if(!doc || !sandbox3d_billiards_ids_valid(binding))return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_document_object table,cue,other,surface;
    if(henka_scene_document_get_object(doc,binding->table,&table)!=HENKA_SUCCESS ||
        !table.interaction.enabled || table.behavior_count ||
        !table.visible || table.parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID ||
        henka_scene_document_get_object(doc,binding->balls[0],&cue)!=HENKA_SUCCESS ||
        !sandbox3d_billiards_sphere_authored(&cue))return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=1U;i<SANDBOX3D_BILLIARDS_BALLS;++i)
    {
        if(henka_scene_document_get_object(doc,binding->balls[i],&other)!=HENKA_SUCCESS ||
            !sandbox3d_billiards_sphere_authored(&other) ||
            other.physics.sphere_radius!=cue.physics.sphere_radius ||
            other.physics.mass!=cue.physics.mass || other.physics.layer!=cue.physics.layer ||
            other.physics.mask!=cue.physics.mask ||
            !(other.physics.layer&other.physics.mask))return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for(size_t i=0U;i<=SANDBOX3D_BILLIARDS_POCKETS;++i)
    {
        const henka_scene_document_id id=i?binding->pockets[i-1U]:binding->surface;
        if(henka_scene_document_get_object(doc,id,&surface)!=HENKA_SUCCESS ||
            !surface.physics.enabled || surface.physics.shape!=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH ||
            !henka_scene_document_native_triangle_collider_eligible(&surface) ||
            !(surface.physics.layer&cue.physics.mask) ||
            !(surface.physics.mask&cue.physics.layer))return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_set_billiards(sandbox3d_play_session* session,
    const sandbox3d_billiards_binding* binding)
{
    if(!session)return HENKA_ERROR_INVALID_ARGUMENT;
    if(session->state!=SANDBOX3D_PLAY_SESSION_STOPPED || session->billiards_binding.table)
        return HENKA_ERROR_INVALID_STATE;
    const henka_result r=sandbox3d_billiards_validate_binding(
        sandbox3d_scene_document_bridge_get_document(session->bridge),binding);
    if(r!=HENKA_SUCCESS)return r;
    session->billiards_binding=*binding;
    /* Thin finite surfaces and a cue impulse need the same certified
     * continuous collision path as the native rack rehearsal. */
    if(session->physics_mode==SANDBOX3D_PLAY_PHYSICS_INHERIT)
        session->physics_mode=SANDBOX3D_PLAY_PHYSICS_TRANSLATION;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_billiards_body_for(const sandbox3d_play_session* session,
    henka_scene_document_id doc,henka_physics_body_id* out)
{
    const size_t at=sandbox3d_play_session_find_snapshot(session,doc);
    if(at==SIZE_MAX || !session->snapshots[at].body)return HENKA_ERROR_INVALID_STATE;
    *out=session->snapshots[at].body;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_billiards_mesh_bounds(const henka_physics_world* world,
    henka_physics_body_id body,henka_vec3* lo,henka_vec3* hi)
{
    henka_physics_body_state s;
    if(henka_physics_body_get_state(world,body,&s)!=HENKA_SUCCESS ||
        s.type!=HENKA_PHYSICS_BODY_STATIC || s.collider.is_trigger ||
        s.collider.shape!=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH ||
        !s.collider.data.triangle_mesh.vertex_count ||
        !s.collider.data.triangle_mesh.vertices)return HENKA_ERROR_INVALID_STATE;
    for(uint32_t i=0U;i<s.collider.data.triangle_mesh.vertex_count;++i)
    {
        const henka_vec3 p=s.collider.data.triangle_mesh.vertices[i];
        const henka_vec3 scaled={p.x*s.transform.scale.x,p.y*s.transform.scale.y,p.z*s.transform.scale.z};
        const henka_vec3 rotated=henka_quat_rotate_vec3(s.transform.rotation,scaled);
        const henka_vec3 v={rotated.x+s.transform.position.x+s.collider.offset.x,
            rotated.y+s.transform.position.y+s.collider.offset.y,
            rotated.z+s.transform.position.z+s.collider.offset.z};
        if(!isfinite(v.x)||!isfinite(v.y)||!isfinite(v.z))return HENKA_ERROR_INVALID_STATE;
        if(i==0U){*lo=v;*hi=v;}
        else{
            lo->x=fminf(lo->x,v.x);lo->y=fminf(lo->y,v.y);lo->z=fminf(lo->z,v.z);
            hi->x=fmaxf(hi->x,v.x);hi->y=fmaxf(hi->y,v.y);hi->z=fmaxf(hi->z,v.z);
        }
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_billiards_restore(sandbox3d_play_session* s);

static henka_result sandbox3d_billiards_prepare(sandbox3d_play_session* s)
{
    s->billiards=(sandbox3d_play_billiards){0};
    if(!s->billiards_binding.table)return HENKA_SUCCESS;
    sandbox3d_play_billiards candidate={0};
    henka_physics_body_id surface;
    henka_vec3 low={0},high={0};
    henka_result r=sandbox3d_billiards_body_for(s,s->billiards_binding.surface,&surface);
    if(r==HENKA_SUCCESS)r=sandbox3d_billiards_mesh_bounds(s->physics_world,surface,&low,&high);
    if(r!=HENKA_SUCCESS)return r;
    candidate.surface_y=high.y;
    candidate.table_center=(henka_vec3){(low.x+high.x)*.5f,high.y,(low.z+high.z)*.5f};
    candidate.table_half_extents=(henka_vec3){(high.x-low.x)*.5f,(high.y-low.y)*.5f,(high.z-low.z)*.5f};
    if(candidate.table_half_extents.x<=0.0f||candidate.table_half_extents.z<=0.0f)
        return HENKA_ERROR_INVALID_STATE;
    henka_vec3 rack={0};
    for(size_t i=0U;i<SANDBOX3D_BILLIARDS_BALLS;++i)
    {
        r=sandbox3d_billiards_body_for(s,s->billiards_binding.balls[i],&candidate.balls[i]);
        henka_physics_body_state body={0};
        if(r==HENKA_SUCCESS)r=henka_physics_body_get_state(s->physics_world,candidate.balls[i],&body);
        if(r!=HENKA_SUCCESS || body.type!=HENKA_PHYSICS_BODY_DYNAMIC ||
            body.collider.shape!=HENKA_PHYSICS_SHAPE_SPHERE || body.collider.is_trigger)
            return HENKA_ERROR_INVALID_STATE;
        if(i==0U)
        {
            candidate.cue_home=body.transform;
            candidate.radius=body.collider.data.sphere.radius;
        }
        else
        {
            rack.x+=body.transform.position.x;rack.z+=body.transform.position.z;
        }
    }
    if(!isfinite(candidate.radius)||candidate.radius<=0.0f)return HENKA_ERROR_INVALID_STATE;
    for(size_t i=0U;i<SANDBOX3D_BILLIARDS_POCKETS;++i)
    {
        r=sandbox3d_billiards_body_for(s,s->billiards_binding.pockets[i],&candidate.pockets[i]);
        if(r==HENKA_SUCCESS)r=sandbox3d_billiards_mesh_bounds(s->physics_world,candidate.pockets[i],&low,&high);
        if(r!=HENKA_SUCCESS || low.y>=candidate.surface_y-candidate.radius)
            return HENKA_ERROR_INVALID_STATE;
    }
    const float dx=rack.x/15.0f-candidate.cue_home.position.x;
    const float dz=rack.z/15.0f-candidate.cue_home.position.z;
    const float length=hypotf(dx,dz);
    if(!isfinite(length)||length<1e-5f)return HENKA_ERROR_INVALID_STATE;
    candidate.initial_aim=(henka_vec3){dx/length,0,dz/length};
    candidate.prepared=true;s->billiards=candidate;
    return sandbox3d_billiards_restore(s);
}

static henka_result sandbox3d_billiards_moving(const sandbox3d_play_session* s,bool* moving)
{
    *moving=false;
    for(size_t i=0U;i<SANDBOX3D_BILLIARDS_BALLS;++i)
    {
        if(s->billiards.pocketed_mask&(UINT32_C(1)<<i))continue;
        henka_physics_body_state state;
        const henka_result r=henka_physics_body_get_state(s->physics_world,s->billiards.balls[i],&state);
        if(r!=HENKA_SUCCESS)return r;
        /* A shot is admitted only at practical rest. Linear and rim
         * velocities use the same physical threshold (2 cm/s). */
        if(henka_vec3_length(state.linear_velocity)>.02f ||
            henka_vec3_length(state.angular_velocity)*s->billiards.radius>.02f)
            *moving=true;
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_billiards_observe(sandbox3d_play_session* s)
{
    sandbox3d_play_billiards* b=&s->billiards;
    if(!b->prepared)return HENKA_SUCCESS;
    size_t count=0U;
    const henka_physics_contact* contacts=henka_physics_world_get_contacts(s->physics_world,&count);
    for(size_t i=0U;i<SANDBOX3D_BILLIARDS_BALLS;++i)
    {
        const uint32_t bit=UINT32_C(1)<<i;
        if((i==0U&&b->scratch)||(b->pocketed_mask&bit))continue;
        henka_physics_body_state state;
        const henka_result r=henka_physics_body_get_state(s->physics_world,b->balls[i],&state);
        if(r!=HENKA_SUCCESS)return r;
        /* Crossing the cloth plane alone is not a pocket. Require the
         * real ball to be fully below it and in actual solid liner contact. */
        if(state.transform.position.y> b->surface_y-b->radius)continue;
        bool pocket=false;
        for(size_t k=0U;k<count&&!pocket;++k)
        {
            if(contacts[k].is_trigger)continue;
            const henka_physics_body_id other=contacts[k].body_a==b->balls[i]?contacts[k].body_b:
                contacts[k].body_b==b->balls[i]?contacts[k].body_a:0U;
            for(size_t j=0U;other&&j<SANDBOX3D_BILLIARDS_POCKETS;++j)
                if(other==b->pockets[j]){pocket=true;break;}
        }
        if(pocket)
        {
            if(i==0U){if(b->scratches==INT32_MAX)return HENKA_ERROR_LIMIT;b->scratch=true;++b->scratches;}
            else b->pocketed_mask|=bit;
        }
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_billiards_get_view(const sandbox3d_play_session* s,
    sandbox3d_billiards_view* out)
{
    if(!out)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=(sandbox3d_billiards_view){0};
    if(!s||s->state!=SANDBOX3D_PLAY_SESSION_RUNNING||!s->billiards.prepared)return HENKA_ERROR_INVALID_STATE;
    const sandbox3d_play_billiards* b=&s->billiards;
    henka_physics_body_state cue;
    henka_result r=henka_physics_body_get_state(s->physics_world,b->balls[0],&cue);
    bool moving=false;if(r==HENKA_SUCCESS)r=sandbox3d_billiards_moving(s,&moving);
    if(r!=HENKA_SUCCESS)return r;
    const bool complete=b->pocketed_mask==UINT32_C(0xfffe);
    *out=(sandbox3d_billiards_view){.active=b->active,.ready=b->active&&!moving&&!b->scratch&&!complete,
        .scratch=b->scratch,.complete=complete,.moving=moving,.pocketed_mask=b->pocketed_mask,
        .shots=b->shots,.scratches=b->scratches,.cue_position=cue.transform.position,
        .initial_aim=b->initial_aim,.table_center=b->table_center,.table_half_extents=b->table_half_extents};
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_billiards_open(sandbox3d_play_session* s,
    henka_ray ray,henka_scene_document_id actor)
{
    if(!s||!s->billiards.prepared||s->billiards.active||s->air_hockey.active||s->foosball.active||!actor ||
        (s->player_controller_id&&actor!=s->player_controller_id))return HENKA_ERROR_INVALID_STATE;
    sandbox3d_play_interaction_target target;
    const henka_result r=sandbox3d_play_session_query_interaction(s,ray,actor,&target);
    if(r!=HENKA_SUCCESS)return r;
    if(target.result!=HENKA_INTERACTION_RESULT_AVAILABLE||target.document_id!=s->billiards_binding.table)
        return HENKA_ERROR_INVALID_STATE;
    s->billiards.active=true;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_billiards_close(sandbox3d_play_session* s)
{
    if(!s||s->state!=SANDBOX3D_PLAY_SESSION_RUNNING||!s->billiards.active)return HENKA_ERROR_INVALID_STATE;
    s->billiards.active=false;return HENKA_SUCCESS;
}

henka_result sandbox3d_play_session_billiards_shoot(sandbox3d_play_session* s,henka_vec3 d,float power)
{
    if(!isfinite(d.x)||!isfinite(d.y)||!isfinite(d.z)||fabsf(d.y)>1e-6f ||
        !isfinite(power)||power<=0.0f||power>1.0f)return HENKA_ERROR_INVALID_ARGUMENT;
    const float length=hypotf(d.x,d.z);
    if(!isfinite(length)||length<1e-5f)return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_billiards_view view={0};
    henka_result r=sandbox3d_play_session_billiards_get_view(s,&view);
    if(r!=HENKA_SUCCESS)return r;
    if(!view.ready)return HENKA_ERROR_INVALID_STATE;
    if(s->billiards.shots==INT32_MAX)return HENKA_ERROR_LIMIT;
    henka_physics_body_state cue;
    r=henka_physics_body_get_state(s->physics_world,s->billiards.balls[0],&cue);
    if(r!=HENKA_SUCCESS)return r;
    /* Calibrated full-power cue launch is 2 m/s before friction. Apply at
     * 0.4 radii above center, as in the measured native break rehearsal. */
    const float impulse=cue.mass*2.0f*power;
    const henka_vec3 point={cue.transform.position.x,cue.transform.position.y+.4f*s->billiards.radius,cue.transform.position.z};
    r=henka_physics_body_apply_impulse_at_point(s->physics_world,cue.id,
        (henka_vec3){d.x/length*impulse,0,d.z/length*impulse},point);
    if(r==HENKA_SUCCESS)++s->billiards.shots;
    return r;
}

henka_result sandbox3d_play_session_billiards_respot(sandbox3d_play_session* s)
{
    sandbox3d_billiards_view v;
    const henka_result result=sandbox3d_play_session_billiards_get_view(s,&v);
    if(result!=HENKA_SUCCESS)return result;
    if(!v.active||!v.scratch||v.moving)return HENKA_ERROR_INVALID_STATE;
    for(size_t i=1U;i<SANDBOX3D_BILLIARDS_BALLS;++i)
    {
        henka_physics_body_state state;
        const henka_result r=henka_physics_body_get_state(s->physics_world,s->billiards.balls[i],&state);
        if(r!=HENKA_SUCCESS)return r;
        const henka_vec3 d={state.transform.position.x-s->billiards.cue_home.position.x,
            state.transform.position.y-s->billiards.cue_home.position.y,
            state.transform.position.z-s->billiards.cue_home.position.z};
        if(henka_vec3_length(d)<2*s->billiards.radius)return HENKA_ERROR_INVALID_STATE;
    }
    const henka_result r=henka_physics_body_set_transform(s->physics_world,
        s->billiards.balls[0],s->billiards.cue_home,true);
    if(r==HENKA_SUCCESS)s->billiards.scratch=false;
    return r;
}


/* Explicit restart is valid even during motion: every table ball resets
 * in the same native transaction, while unrelated scene bodies survive. */
henka_result sandbox3d_play_session_billiards_new_rack(sandbox3d_play_session* s)
{
    if(!s||!s->billiards.prepared||!s->billiards.active)return HENKA_ERROR_INVALID_STATE;
    sandbox3d_play_billiards* b=&s->billiards;
    const henka_result r=henka_physics_world_reset_selected(s->physics_world,b->balls,SANDBOX3D_BILLIARDS_BALLS);
    if(r==HENKA_SUCCESS)
    {
        b->pocketed_mask=0;b->shots=0;b->scratches=0;b->scratch=false;
        b->restored=true; /* replace any older saved round, even before shooting */
    }
    return r;
}

/* Versioned native round checkpoint in scene-local State. The reserved
 * identity belongs to the interactable table, which is admitted only
 * without any attached script behavior. No script grants expose it. */
enum { BILLIARDS_CHECKPOINT_IDS=2+SANDBOX3D_BILLIARDS_BALLS+SANDBOX3D_BILLIARDS_POCKETS,
    BILLIARDS_CHECKPOINT_KEYS=5+BILLIARDS_CHECKPOINT_IDS*2+SANDBOX3D_BILLIARDS_BALLS*5 };
typedef struct sandbox3d_billiards_saved_ball
{
    henka_vec3 position,linear,angular;
    henka_quat rotation;
} sandbox3d_billiards_saved_ball;

static void sandbox3d_billiards_checkpoint_ids(const sandbox3d_billiards_binding* b,
    henka_scene_document_id ids[BILLIARDS_CHECKPOINT_IDS])
{
    size_t at=0U;ids[at++]=b->table;ids[at++]=b->surface;
    for(size_t i=0;i<SANDBOX3D_BILLIARDS_BALLS;++i)ids[at++]=b->balls[i];
    for(size_t i=0;i<SANDBOX3D_BILLIARDS_POCKETS;++i)ids[at++]=b->pockets[i];
}
static henka_script_state_identity sandbox3d_billiards_checkpoint_identity(const sandbox3d_play_session* s)
{return (henka_script_state_identity){s->billiards_binding.table,UINT64_MAX};}
static henka_script_state_value sandbox3d_billiards_word(uint32_t bits)
{
    henka_script_state_value v={.type=HENKA_SCRIPT_STATE_VALUE_I32};
    memcpy(&v.as.i32,&bits,sizeof bits);return v;
}
static henka_script_state_value sandbox3d_billiards_vec(henka_vec3 x)
{return (henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_VEC3,.as.vec3=x};}

static henka_result sandbox3d_billiards_save(sandbox3d_play_session* s)
{
    const sandbox3d_play_billiards* b=&s->billiards;
    if(!b->prepared||!s->script_state_store||(!b->restored&&!b->shots&&!b->scratches&&!b->pocketed_mask))
        return HENKA_SUCCESS;
    henka_script_state_value fields[BILLIARDS_CHECKPOINT_KEYS];
    size_t n=0U;
    fields[n++]=sandbox3d_billiards_word(1);
    fields[n++]=sandbox3d_billiards_word(b->pocketed_mask);
    fields[n++]=sandbox3d_billiards_word(b->shots);
    fields[n++]=sandbox3d_billiards_word(b->scratches);
    fields[n++]=(henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_BOOL,.as.boolean=b->scratch};
    henka_scene_document_id ids[BILLIARDS_CHECKPOINT_IDS];sandbox3d_billiards_checkpoint_ids(&s->billiards_binding,ids);
    for(size_t i=0U;i<BILLIARDS_CHECKPOINT_IDS;++i)
    {
        fields[n++]=sandbox3d_billiards_word((uint32_t)ids[i]);
        fields[n++]=sandbox3d_billiards_word((uint32_t)(ids[i]>>32));
    }
    for(size_t i=0U;i<SANDBOX3D_BILLIARDS_BALLS;++i)
    {
        henka_physics_body_state state;
        const henka_result r=henka_physics_body_get_state(s->physics_world,b->balls[i],&state);
        if(r!=HENKA_SUCCESS)return r;
        fields[n++]=sandbox3d_billiards_vec(state.transform.position);
        fields[n++]=sandbox3d_billiards_vec((henka_vec3){state.transform.rotation.x,state.transform.rotation.y,state.transform.rotation.z});
        fields[n++]=(henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_FLOAT32,.as.f32=state.transform.rotation.w};
        fields[n++]=sandbox3d_billiards_vec(state.linear_velocity);
        fields[n++]=sandbox3d_billiards_vec(state.angular_velocity);
    }
    if(n!=BILLIARDS_CHECKPOINT_KEYS)return HENKA_ERROR_INVALID_STATE;
    /* All records validate in an independent candidate; resource failure
     * cannot leave a partially published native round or alter other State. */
    henka_script_state_store* candidate=NULL;
    henka_result r=henka_script_state_store_clone(s->script_state_store,&candidate);
    for(size_t i=0U;r==HENKA_SUCCESS&&i<n;++i)
        r=henka_script_state_store_set(candidate,sandbox3d_billiards_checkpoint_identity(s),
            (uint32_t)i+1U,fields[i]);
    if(r==HENKA_SUCCESS)r=henka_script_state_store_commit_candidate(s->script_state_store,candidate);
    henka_script_state_store_destroy(candidate);return r;
}

static henka_result sandbox3d_billiards_restore(sandbox3d_play_session* s)
{
    if(!s->script_state_store)return HENKA_SUCCESS;
    const henka_script_state_identity id=sandbox3d_billiards_checkpoint_identity(s);
    henka_script_state_value fields[BILLIARDS_CHECKPOINT_KEYS];
    size_t present_count=0U;
    for(size_t i=0U;i<BILLIARDS_CHECKPOINT_KEYS;++i)
    {
        bool present=false;const henka_result r=henka_script_state_store_get(s->script_state_store,id,
            (uint32_t)i+1U,&fields[i],&present);
        if(r!=HENKA_SUCCESS)return r;
        if(present)++present_count;
    }
    if(!present_count)return HENKA_SUCCESS;
    if(present_count!=BILLIARDS_CHECKPOINT_KEYS)return HENKA_ERROR_INVALID_ARGUMENT;
    size_t n=0U;
    for(size_t i=0U;i<4;++i)if(fields[i].type!=HENKA_SCRIPT_STATE_VALUE_I32)return HENKA_ERROR_INVALID_ARGUMENT;
    if(fields[n++].as.i32!=1)return HENKA_ERROR_INVALID_ARGUMENT;
    const int32_t mask=fields[n++].as.i32,shots=fields[n++].as.i32,scratches=fields[n++].as.i32;
    if(mask<0||(mask&~INT32_C(0xfffe))||shots<0||scratches<0||
        fields[n].type!=HENKA_SCRIPT_STATE_VALUE_BOOL)return HENKA_ERROR_INVALID_ARGUMENT;
    const bool scratch=fields[n++].as.boolean;
    if(scratch&&!scratches)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_document_id ids[BILLIARDS_CHECKPOINT_IDS];sandbox3d_billiards_checkpoint_ids(&s->billiards_binding,ids);
    for(size_t i=0U;i<BILLIARDS_CHECKPOINT_IDS;++i)
    {
        uint32_t lo,hi;
        if(fields[n].type!=HENKA_SCRIPT_STATE_VALUE_I32||fields[n+1U].type!=HENKA_SCRIPT_STATE_VALUE_I32)
            return HENKA_ERROR_INVALID_ARGUMENT;
        memcpy(&lo,&fields[n++].as.i32,sizeof lo);memcpy(&hi,&fields[n++].as.i32,sizeof hi);
        if((((uint64_t)hi<<32)|lo)!=ids[i])return HENKA_ERROR_INVALID_ARGUMENT;
    }
    sandbox3d_billiards_saved_ball balls[SANDBOX3D_BILLIARDS_BALLS];
    for(size_t i=0U;i<SANDBOX3D_BILLIARDS_BALLS;++i)
    {
        if(fields[n].type!=HENKA_SCRIPT_STATE_VALUE_VEC3||fields[n+1].type!=HENKA_SCRIPT_STATE_VALUE_VEC3||
            fields[n+2].type!=HENKA_SCRIPT_STATE_VALUE_FLOAT32||fields[n+3].type!=HENKA_SCRIPT_STATE_VALUE_VEC3||
            fields[n+4].type!=HENKA_SCRIPT_STATE_VALUE_VEC3)return HENKA_ERROR_INVALID_ARGUMENT;
        balls[i].position=fields[n++].as.vec3;
        const henka_vec3 xyz=fields[n++].as.vec3;
        balls[i].rotation=(henka_quat){xyz.x,xyz.y,xyz.z,fields[n++].as.f32};
        balls[i].linear=fields[n++].as.vec3;balls[i].angular=fields[n++].as.vec3;
        const henka_quat q=balls[i].rotation;
        const float norm=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
        if(!isfinite(norm)||fabsf(norm-1.0f)>.001f)return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(n!=BILLIARDS_CHECKPOINT_KEYS)return HENKA_ERROR_INVALID_ARGUMENT;
    /* This is a not-yet-published Play startup candidate. A rejected
     * transform/velocity aborts startup, restoring authored scene and
     * destroying copied bodies. The persistent State is never edited here. */
    for(size_t i=0U;i<SANDBOX3D_BILLIARDS_BALLS;++i)
    {
        henka_transform t=henka_transform_identity();
        t.position=balls[i].position;t.rotation=balls[i].rotation;
        const henka_physics_body_id body=s->billiards.balls[i];
        henka_result r=henka_physics_body_set_transform(s->physics_world,body,t,true);
        if(r==HENKA_SUCCESS)r=henka_physics_body_set_linear_velocity(s->physics_world,body,balls[i].linear);
        if(r==HENKA_SUCCESS)r=henka_physics_body_set_angular_velocity(s->physics_world,body,balls[i].angular);
        if(r!=HENKA_SUCCESS)return r;
    }
    s->billiards.pocketed_mask=(uint32_t)mask;s->billiards.shots=(uint32_t)shots;
    s->billiards.scratches=(uint32_t)scratches;s->billiards.scratch=scratch;s->billiards.restored=true;
    return HENKA_SUCCESS;
}

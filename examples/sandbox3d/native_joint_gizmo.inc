/* Joint drag routing reuses the native editor gizmo's single drag owner.
 * This file is included after the viewport scope and transform helpers. */
static bool sandbox3d_rig_world_frame(const sandbox3d_state* state,henka_transform* world)
{
    if (henka_scene_get_entity_world_transform(state->scene,
        sandbox3d_authoring_object_get_entity(state->authoring_object),world)!=HENKA_SUCCESS)
        return false;
    henka_transform rigid=*world;
    rigid.scale=(henka_vec3){1,1,1};
    if (!henka_skeleton_transform_valid(rigid) ||
        !isfinite(world->scale.x) || !isfinite(world->scale.y) || !isfinite(world->scale.z) ||
        fabsf(world->scale.x)<1e-6f || fabsf(world->scale.y)<1e-6f || fabsf(world->scale.z)<1e-6f)
        return false;
    if (state->gizmo.mode==SANDBOX3D_GIZMO_MODE_ROTATE &&
        (world->scale.x<=0.0f || world->scale.y<=0.0f || world->scale.z<=0.0f ||
         fabsf(world->scale.x-world->scale.y)>1e-5f*world->scale.x ||
         fabsf(world->scale.x-world->scale.z)>1e-5f*world->scale.x))
        return false;
    return true;
}

static bool sandbox3d_rig_gizmo_pose(const sandbox3d_state* state,henka_skeleton_pose* pose)
{
    if (!sandbox3d_rig_viewport_active(state) ||
        (state->gizmo.mode!=SANDBOX3D_GIZMO_MODE_MOVE && state->gizmo.mode!=SANDBOX3D_GIZMO_MODE_ROTATE))
        return false;
    const sandbox3d_authoring_object* object=state->authoring_object;
    const henka_skeleton* rig=sandbox3d_authoring_object_get_rig(object);
    if (!rig || state->native_rig_joint>=rig->count ||
        sandbox3d_authoring_object_animation_playing(object) ||
        sandbox3d_authoring_object_has_weight_edit(object))
        return false;
    henka_skeletal_player player;
    if (sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS && player.incoming)
        return false;
    if (sandbox3d_authoring_object_get_skin_binding(object))
    {
        if (!sandbox3d_authoring_object_skin_binding_is_current(object)) return false;
    }
    else
    {
        for (size_t i=0U;i<sandbox3d_authoring_object_get_clip_slot_count(object);++i)
            if (sandbox3d_authoring_object_get_clip_at(object,i)) return false;
    }
    if (sandbox3d_authoring_object_has_skin_preview(object))
        return sandbox3d_authoring_object_get_skin_preview_pose(object,pose)==HENKA_SUCCESS;
    return henka_skeleton_rest_pose(rig,pose)==HENKA_SUCCESS;
}

static bool sandbox3d_rig_gizmo_target(const sandbox3d_state* state,henka_transform* out)
{
    henka_skeleton_pose pose={0};
    henka_transform world={0};
    henka_skeleton_segments segments={0};
    bool valid=sandbox3d_rig_gizmo_pose(state,&pose) &&
        sandbox3d_rig_world_frame(state,&world) &&
        henka_skeleton_evaluate_segments(sandbox3d_authoring_object_get_rig(state->authoring_object),
            &pose,&segments)==HENKA_SUCCESS;
    if (valid)
    {
        henka_transform target=henka_transform_identity();
        target.position=sandbox3d_transform_authoring_point(world,segments.bones[state->native_rig_joint].origin);
        valid=henka_skeleton_transform_valid(target);
        if (valid) *out=target;
    }
    henka_skeleton_segments_destroy(&segments);
    henka_skeleton_pose_destroy(&pose);
    return valid;
}

static bool sandbox3d_begin_rig_drag(sandbox3d_state* state)
{
    henka_skeleton_pose baseline={0};
    henka_transform world={0};
    if (!sandbox3d_rig_gizmo_pose(state,&baseline) || !sandbox3d_rig_world_frame(state,&world))
    {
        henka_skeleton_pose_destroy(&baseline);
        return false;
    }
    henka_skeleton_pose_destroy(&state->native_rig_drag_baseline);
    state->native_rig_drag_baseline=baseline;
    state->native_rig_drag_world=world;
    state->native_rig_drag_scene=state->scene;
    state->native_rig_drag_revision=sandbox3d_authoring_object_get_geometry_revision(state->authoring_object);
    state->native_rig_drag_joint=state->native_rig_joint;
    state->native_rig_drag_bound=sandbox3d_authoring_object_get_skin_binding(state->authoring_object)!=NULL;
    state->native_rig_drag_had_preview=sandbox3d_authoring_object_has_skin_preview(state->authoring_object);
    state->native_rig_drag_published=false;
    state->native_rig_drag_active=true;
    return true;
}

static henka_result sandbox3d_publish_rig_drag_pose(sandbox3d_authoring_object* object,
    uint32_t bone,bool bound,const henka_skeleton_pose* pose)
{
    if (bound) return sandbox3d_authoring_object_preview_joint_drag(object,pose);
    const henka_skeleton* rig=sandbox3d_authoring_object_get_rig(object);
    if (!rig || bone>=rig->count || pose->count!=rig->count) return HENKA_ERROR_INVALID_STATE;
    henka_skeleton next={0};
    henka_result r=henka_skeleton_clone(rig,&next);
    if (r!=HENKA_SUCCESS) return r;
    henka_skeleton_bone b=next.bones[bone];
    b.rest=pose->local[bone];
    r=henka_skeleton_replace(&next,bone,&b);
    if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_set_rig(object,&next);
    henka_skeleton_destroy(&next);
    return r;
}

static bool sandbox3d_rig_same_world(henka_transform a,henka_transform b)
{
    return a.position.x==b.position.x && a.position.y==b.position.y && a.position.z==b.position.z &&
        a.rotation.x==b.rotation.x && a.rotation.y==b.rotation.y && a.rotation.z==b.rotation.z &&
        a.rotation.w==b.rotation.w && a.scale.x==b.scale.x && a.scale.y==b.scale.y && a.scale.z==b.scale.z;
}

static henka_result sandbox3d_restore_joint_baseline(sandbox3d_state* state,
    sandbox3d_authoring_object* object)
{
    if (!state->native_rig_drag_bound)
        return sandbox3d_publish_rig_drag_pose(object,state->native_rig_drag_joint,false,
            &state->native_rig_drag_baseline);
    if (state->native_rig_drag_had_preview)
        return sandbox3d_authoring_object_finish_joint_drag(object,&state->native_rig_drag_baseline);
    const henka_result result=sandbox3d_authoring_object_cancel_preview(object);
    if (result!=HENKA_SUCCESS)
        (void)sandbox3d_authoring_object_finish_joint_drag(object,NULL);
    return result;
}

static henka_result sandbox3d_apply_rig_drag(sandbox3d_state* state,henka_transform target)
{
    henka_transform world={0};
    if (!state->native_rig_drag_active || state->native_rig_drag_scene!=state->scene ||
        !sandbox3d_rig_viewport_active(state) || state->native_rig_drag_joint!=state->native_rig_joint ||
        sandbox3d_authoring_object_get_entity(state->authoring_object)!=state->gizmo.drag.target_entity ||
        sandbox3d_authoring_object_get_geometry_revision(state->authoring_object)!=state->native_rig_drag_revision ||
        (henka_gizmo_mode)state->gizmo.mode!=state->gizmo.drag.active_mode ||
        !sandbox3d_rig_world_frame(state,&world) || !sandbox3d_rig_same_world(world,state->native_rig_drag_world))
        return HENKA_ERROR_INVALID_STATE;
    if (sandbox3d_rig_same_world(target,state->gizmo.drag.drag_start_transform))
    {
        if (!state->native_rig_drag_published) return HENKA_SUCCESS;
        const henka_result restored=sandbox3d_restore_joint_baseline(state,state->authoring_object);
        state->native_rig_drag_published=false;
        if (restored==HENKA_SUCCESS) sandbox3d_rig_load_form(state,state->authoring_object);
        return restored;
    }
    const henka_skeleton* rig=sandbox3d_authoring_object_get_rig(state->authoring_object);
    const henka_quat q=henka_quat_normalize(world.rotation),inverse={-q.x,-q.y,-q.z,q.w};
    henka_vec3 position;
    henka_quat delta;
    const henka_vec3* p=NULL;
    const henka_quat* d=NULL;
    if (state->gizmo.drag.active_mode==HENKA_GIZMO_MODE_MOVE)
    {
        const henka_vec3 local=henka_quat_rotate_vec3(inverse,henka_vec3_subtract(target.position,world.position));
        position=(henka_vec3){local.x/world.scale.x,local.y/world.scale.y,local.z/world.scale.z};
        p=&position;
    }
    else if (state->gizmo.drag.active_mode==HENKA_GIZMO_MODE_ROTATE)
    {
        delta=henka_quat_normalize(henka_quat_multiply(henka_quat_multiply(inverse,target.rotation),q));
        d=&delta;
    }
    else return HENKA_ERROR_INVALID_STATE;
    henka_skeleton_pose pose={0};
    henka_result r=henka_skeleton_pose_transform_joint(rig,&state->native_rig_drag_baseline,
        state->native_rig_drag_joint,p,d,&pose);
    if (r==HENKA_SUCCESS)
        r=sandbox3d_publish_rig_drag_pose(state->authoring_object,state->native_rig_drag_joint,
            state->native_rig_drag_bound,&pose);
    henka_skeleton_pose_destroy(&pose);
    if (r==HENKA_SUCCESS)
    {
        state->native_rig_drag_published=true;
        sandbox3d_rig_load_form(state,state->authoring_object);
    }
    return r;
}

static void sandbox3d_finish_rig_drag(sandbox3d_state* state,bool cancel)
{
    if (!state->native_rig_drag_active) return;
    state->native_rig_drag_active=false;
    if ((cancel || state->native_rig_drag_bound) && state->native_rig_drag_published && state->native_rig_drag_scene==state->scene)
    {
        sandbox3d_authoring_object* object=sandbox3d_find_authoring_object(state,state->gizmo.drag.target_entity);
        if (object && sandbox3d_authoring_object_get_geometry_revision(object)==state->native_rig_drag_revision)
        {
            const henka_result r=cancel ? sandbox3d_restore_joint_baseline(state,object)
                : sandbox3d_authoring_object_finish_joint_drag(object,NULL);
            if (r==HENKA_SUCCESS && object==state->authoring_object) sandbox3d_rig_load_form(state,object);
            if (r!=HENKA_SUCCESS)
                HENKA_LOG_ERROR("Joint drag could not finish (%s). Last valid state retained.",
                    henka_result_to_string(r));
        }
    }
    henka_skeleton_pose_destroy(&state->native_rig_drag_baseline);
}

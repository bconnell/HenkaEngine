/* Native numeric rig/weight controls operate only on the session-owned
 * authoring object. The mesh's committed geometry remains the rest source. */
static bool sandbox3d_rig_uint(const char* text,uint32_t* value)
{
    if (!text || !text[0]) return false;
    uint32_t n=0U;
    for (const char* p=text;*p;++p)
    {
        if (*p<'0' || *p>'9') return false;
        const uint32_t digit=(uint32_t)(*p-'0');
        if (n>(UINT32_MAX-digit)/10U) return false;
        n=n*10U+digit;
    }
    *value=n;
    return true;
}

static bool sandbox3d_rig_rotation(const char* text,henka_quat* out)
{
    float v[4];
    const char* cursor=text;
    for (size_t i=0U;i<4U;++i)
    {
        char* end=NULL;
        errno=0;
        v[i]=strtof(cursor,&end);
        if (end==cursor || errno==ERANGE || !isfinite(v[i])) return false;
        if (i<3U) {if (*end!=',') return false;cursor=end+1;}
        else if (*end!='\0') return false;
    }
    const henka_quat q={v[0],v[1],v[2],v[3]};
    henka_transform t=henka_transform_identity();t.rotation=q;
    if (!henka_skeleton_transform_valid(t)) return false;
    *out=q;
    return true;
}

static void sandbox3d_rig_load_transform(sandbox3d_state* state,henka_transform t)
{
    (void)snprintf(state->native_rig_position,sizeof(state->native_rig_position),
        "%.9g,%.9g,%.9g",(double)t.position.x,(double)t.position.y,(double)t.position.z);
    (void)snprintf(state->native_rig_rotation,sizeof(state->native_rig_rotation),
        "%.9g,%.9g,%.9g,%.9g",(double)t.rotation.x,(double)t.rotation.y,
        (double)t.rotation.z,(double)t.rotation.w);
}

static void sandbox3d_rig_load_form(sandbox3d_state* state,sandbox3d_authoring_object* object)
{
    const henka_skeleton* rig=sandbox3d_authoring_object_get_rig(object);
    if (!rig || !rig->count)
    {
        state->native_rig_joint=0U;
        (void)snprintf(state->native_rig_name,sizeof(state->native_rig_name),"root");
        (void)snprintf(state->native_rig_parent,sizeof(state->native_rig_parent),"root");
        (void)snprintf(state->native_rig_length,sizeof(state->native_rig_length),"1");
        sandbox3d_rig_load_transform(state,henka_transform_identity());
        return;
    }
    if (state->native_rig_joint>=rig->count) state->native_rig_joint=(uint32_t)(rig->count-1U);
    const henka_skeleton_bone* bone=&rig->bones[state->native_rig_joint];
    (void)snprintf(state->native_rig_name,sizeof(state->native_rig_name),"%s",bone->name);
    if (bone->parent==HENKA_SKELETON_NO_PARENT)
        (void)snprintf(state->native_rig_parent,sizeof(state->native_rig_parent),"root");
    else
        (void)snprintf(state->native_rig_parent,sizeof(state->native_rig_parent),"%u",(unsigned)bone->parent);
    (void)snprintf(state->native_rig_length,sizeof(state->native_rig_length),"%.9g",(double)bone->length);
    const henka_skeleton_pose* pose=sandbox3d_authoring_object_borrow_skin_preview_pose(object);
    sandbox3d_rig_load_transform(state,pose?pose->local[state->native_rig_joint]:bone->rest);
}

static bool sandbox3d_rig_read_transform(const sandbox3d_state* state,henka_transform* out)
{
    henka_transform t=henka_transform_identity();
    if (!sandbox3d_parse_modifier_vector(state->native_rig_position,&t.position) ||
        !sandbox3d_rig_rotation(state->native_rig_rotation,&t.rotation)) return false;
    *out=t;
    return true;
}

static bool sandbox3d_rig_read_bone(const sandbox3d_state* state,henka_skeleton_bone* out)
{
    henka_skeleton_bone bone={0};
    const size_t n=strlen(state->native_rig_name);
    if (!n || n>=sizeof(bone.name) ||
        !sandbox3d_rig_read_transform(state,&bone.rest) ||
        !sandbox3d_sculpt_parse(state->native_rig_length,&bone.length) || !(bone.length>0.0f))
        return false;
    memcpy(bone.name,state->native_rig_name,n+1U);
    if (strcmp(state->native_rig_parent,"root")==0) bone.parent=HENKA_SKELETON_NO_PARENT;
    else if (!sandbox3d_rig_uint(state->native_rig_parent,&bone.parent) ||
        bone.parent==HENKA_SKELETON_NO_PARENT) return false;
    *out=bone;
    return true;
}

static void sandbox3d_rig_label(sandbox3d_state* state,henka_ui_rect viewport,const char* text)
{
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
        (void)henka_ui_label(state->ui,row.x,row.y+5.0f,0.8f,text);
}

static void sandbox3d_rig_field(sandbox3d_state* state,henka_ui_rect viewport,const char* id,
    const char* label,char* value,size_t capacity)
{
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        bool changed=false;
        (void)henka_ui_label(state->ui,row.x,row.y+6.0f,0.8f,label);
        (void)henka_ui_text_field(state->ui,id,(henka_ui_rect){row.x+94.0f,row.y,row.width-94.0f,24.0f},
            value,capacity,&changed);
    }
}

static bool sandbox3d_rig_button(sandbox3d_state* state,henka_ui_rect viewport,
    const char* id,const char* label)
{
    henka_ui_rect row;
    return sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,id,(henka_ui_rect){row.x,row.y,row.width,24.0f},label);
}

static void sandbox3d_rig_result(sandbox3d_state* state,const char* action,henka_result result)
{
    sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,"%s: %s.",action,henka_result_to_string(result));
}

static henka_result sandbox3d_skin_asset_path(henka_engine* engine,const char* name,char** out)
{
    if (!engine || !name || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    const size_t n=strlen(name);
    if (!n || n>40U) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<n;++i)
    {
        const char c=name[i];
        if (!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_'))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    char relative[80];
    const int written=snprintf(relative,sizeof(relative),"characters/%s.hskn",name);
    if (written<0 || (size_t)written>=sizeof(relative)) return HENKA_ERROR_LIMIT;
    return henka_path_resolve_confined(henka_engine_get_user_data_base_path(engine),relative,out);
}

static henka_result sandbox3d_import_skin_asset(henka_engine* engine,sandbox3d_state* state,const char* path)
{
    if (!engine || !state || !state->scene || !path) return HENKA_ERROR_INVALID_ARGUMENT;
    if (sandbox3d_game_authoring_is_play_locked(state->game_authoring))
        return HENKA_ERROR_INVALID_STATE;
    const henka_entity entity=henka_scene_create_entity_named(state->scene,state->native_skin_asset_name);
    if (entity==HENKA_INVALID_ENTITY) return HENKA_ERROR_LIMIT;
    sandbox3d_authoring_object* object=NULL;
    henka_result r=sandbox3d_authoring_object_create_from_binding_file(
        engine,state->scene,entity,path,32U,&object);
    if (r==HENKA_SUCCESS && !sandbox3d_register_authoring_object(state,object))
        r=HENKA_ERROR_LIMIT;
    if (r==HENKA_SUCCESS && state->physics.world)
        r=sandbox3d_bind_authoring_physics(state,object,HENKA_INVALID_ENTITY);
    if (r!=HENKA_SUCCESS)
    {
        sandbox3d_release_authoring_physics(state,object);
        sandbox3d_unregister_authoring_object(state,object);
        sandbox3d_authoring_object_destroy(object);
        henka_scene_destroy_entity(state->scene,entity);
    }
    /* Keep selection unchanged during Details traversal. The imported
     * independent entity is available in the scene hierarchy next frame. */
    return r;
}

static void sandbox3d_draw_native_rig(henka_engine* engine,sandbox3d_state* state,
    henka_entity entity,henka_ui_rect viewport)
{
    sandbox3d_authoring_object* object=state->authoring_object;
    if (!object) return;
    const henka_skeleton* rig=sandbox3d_authoring_object_get_rig(object);
    if (!rig) return;
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(object);
    if (!state->native_rig_initialized || state->native_rig_object!=object || state->native_rig_owner!=entity ||
        state->native_rig_revision!=revision)
    {
        state->native_rig_initialized=true;
        state->native_rig_object=object;
        state->native_rig_owner=entity;state->native_rig_revision=revision;
        state->native_rig_joint=0U;state->native_rig_confirm_unbind=false;
        state->native_skin_confirm_clear_history=false;
        state->native_rig_viewport_select=false;
        state->native_skin_viewport_paint=false;
        state->native_skin_stroke_active=false;
        sandbox3d_rig_load_form(state,object);
        (void)snprintf(state->native_rig_influences,sizeof(state->native_rig_influences),"4");
        (void)snprintf(state->native_rig_radius,sizeof(state->native_rig_radius),"1");
        (void)snprintf(state->native_rig_strength,sizeof(state->native_rig_strength),"0.5");
        (void)snprintf(state->native_rig_target,sizeof(state->native_rig_target),"1");
        (void)snprintf(state->native_skin_work_ms,sizeof(state->native_skin_work_ms),"4");
        (void)snprintf(state->native_skin_spacing,sizeof(state->native_skin_spacing),"4");
        (void)snprintf(state->native_skin_asset_name,sizeof(state->native_skin_asset_name),"character");
        state->native_clip_confirm_discard=false;
        state->native_ik_expanded=false;
        (void)snprintf(state->native_ik_root,sizeof(state->native_ik_root),"0");
        (void)snprintf(state->native_ik_target,sizeof(state->native_ik_target),"1,1,0");
        (void)snprintf(state->native_ik_limit,sizeof(state->native_ik_limit),"180");
        (void)snprintf(state->native_ik_iterations,sizeof(state->native_ik_iterations),"32");
        (void)snprintf(state->native_ik_tolerance,sizeof(state->native_ik_tolerance),"0.001");
        state->native_clip_slot_seen=SIZE_MAX;
        (void)snprintf(state->native_clip_target,sizeof(state->native_clip_target),"2");
        (void)snprintf(state->native_clip_fade,sizeof(state->native_clip_fade),"250");
        state->native_clip_step=false;
        state->native_clip_mode=HENKA_SKELETAL_CLAMP;
        (void)snprintf(state->native_clip_name,sizeof(state->native_clip_name),"clip");
        const henka_skeletal_clip* clip=sandbox3d_authoring_object_get_clip(object);
        (void)snprintf(state->native_clip_duration,sizeof(state->native_clip_duration),"%u",
            (unsigned)(clip?henka_skeletal_clip_get_duration(clip):1000U));
        (void)snprintf(state->native_clip_tick,sizeof(state->native_clip_tick),"0");
        (void)snprintf(state->native_clip_move,sizeof(state->native_clip_move),"0");
    }
    const bool preview=sandbox3d_authoring_object_has_skin_preview(object);
    if (state->native_rig_drag_active)
    {
        sandbox3d_rig_label(state,viewport,"Joint drag active. Release to finish; Escape cancels.");
        return;
    }
    if (state->native_skin_stroke_active && state->native_skin_stroke_owner==object)
    {
        char pending[128];
        (void)snprintf(pending,sizeof(pending),"%zu pending stroke segments",
            state->native_skin_stroke_queue.count);
        sandbox3d_rig_label(state,viewport,state->native_skin_stroke_closing?
            "Finishing captured stroke; Escape cancels.":"Painting; release to finish; Escape cancels.");
        sandbox3d_rig_label(state,viewport,pending);
        return;
    }
    if (sandbox3d_rig_button(state,viewport,"native_rig_expand",
        preview?"Rig & Skin (pose preview)":
        state->native_rig_expanded?"Rig & Skin (collapse)":"Rig & Skin (expand)") && !preview)
    {
        state->native_rig_expanded=!state->native_rig_expanded;
        state->native_rig_confirm_unbind=false;
        state->native_skin_confirm_clear_history=false;
        if (!state->native_rig_expanded) {state->native_rig_viewport_select=false;state->native_skin_viewport_paint=false;state->native_skin_stroke_active=false;}
    }
    if (!state->native_rig_expanded && !preview) return;
    if (preview && sandbox3d_rig_button(state,viewport,"native_rig_cancel","Cancel Pose / Restore Rest"))
    {
        const henka_result r=sandbox3d_authoring_object_cancel_preview(object);
        sandbox3d_rig_result(state,"Pose cancel",r);
        if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
        return;
    }
    if (state->modeling_operator.active ||
        (sandbox3d_authoring_object_has_preview(object) && !preview))
    {
        sandbox3d_rig_label(state,viewport,"Finish the active modeling preview first.");
        return;
    }
    if (rig->count && sandbox3d_rig_button(state,viewport,"native_rig_viewport",
        state->native_rig_viewport_select?"Exit X-ray Bone Select":"Show Bones / X-ray Select"))
    {
        state->native_rig_viewport_select=!state->native_rig_viewport_select;
        state->native_skin_viewport_paint=false;
        state->native_skin_stroke_active=false;
    }
    if (state->native_rig_viewport_select)
    {
        sandbox3d_rig_label(state,viewport,"Select: click a bone; Move / Rotate: drag its gizmo.");
        sandbox3d_rig_label(state,viewport,"Bound rigs preview pose; unbound rigs edit rest.");
    }
    if (sandbox3d_authoring_object_animation_playing(object))
    {
        sandbox3d_rig_label(state,viewport,"Pause Animation Clip before editing joints.");
        return;
    }
    const henka_skin_binding* binding=sandbox3d_authoring_object_get_skin_binding(object);
    const bool current=sandbox3d_authoring_object_skin_binding_is_current(object);
    sandbox3d_rig_label(state,viewport,binding?
        (current?"Bound rig; rest hierarchy locked":"Stale binding; unbind before rebinding"):
        "Session rig; not yet part of Save Asset");

    if (!sandbox3d_game_authoring_is_play_locked(state->game_authoring))
    {
        sandbox3d_rig_field(state,viewport,"native_skin_asset_name","Character file",
            state->native_skin_asset_name,sizeof(state->native_skin_asset_name));
        sandbox3d_rig_label(state,viewport,"Files: user data / characters / name.hskn");
        if (binding && sandbox3d_rig_button(state,viewport,"native_skin_save",
            current?"Save / Replace Rest Binding":"Save / Replace Last Bound Rest"))
        {
            char* path=NULL;
            henka_result r=sandbox3d_skin_asset_path(engine,state->native_skin_asset_name,&path);
            if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_save_binding(object,path);
            henka_free(path);
            sandbox3d_rig_result(state,"Save character binding",r);
        }
        if (!preview && sandbox3d_rig_button(state,viewport,"native_skin_import","Import as New Scene Character"))
        {
            char* path=NULL;
            henka_result r=sandbox3d_skin_asset_path(engine,state->native_skin_asset_name,&path);
            if (r==HENKA_SUCCESS) r=sandbox3d_import_skin_asset(engine,state,path);
            henka_free(path);
            sandbox3d_rig_result(state,r==HENKA_SUCCESS?
                "Character imported; select it in the hierarchy":"Import character binding",r);
            return;
        }
    }
    if (binding && !preview)
    {
        if (sandbox3d_rig_button(state,viewport,"native_rig_unbind",
            state->native_rig_confirm_unbind?"Confirm discard skin weights":"Unbind Skin (discards weights)"))
        {
            if (!state->native_rig_confirm_unbind) state->native_rig_confirm_unbind=true;
            else
            {
                state->native_skin_confirm_clear_history=false;
                const henka_result r=sandbox3d_authoring_object_unbind_skin(object);
                sandbox3d_rig_result(state,"Unbind",r);
                state->native_rig_confirm_unbind=false;
                if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
                return;
            }
        }
        if (state->native_rig_confirm_unbind &&
            sandbox3d_rig_button(state,viewport,"native_rig_unbind_cancel","Keep Existing Weights"))
            state->native_rig_confirm_unbind=false;
    }
    if (binding && !current) return;
    if (rig->count)
    {
        if (state->native_rig_joint>=rig->count) state->native_rig_joint=(uint32_t)(rig->count-1U);
        char label[128];
        const henka_skeleton_bone* bone=&rig->bones[state->native_rig_joint];
        (void)snprintf(label,sizeof(label),"Bone %u / %zu: %s",
            (unsigned)state->native_rig_joint,rig->count-1U,bone->name);
        sandbox3d_rig_label(state,viewport,label);
        if (bone->parent==HENKA_SKELETON_NO_PARENT)
            sandbox3d_rig_label(state,viewport,"Parent: root");
        else
        {
            (void)snprintf(label,sizeof(label),"Parent %u: %s",(unsigned)bone->parent,rig->bones[bone->parent].name);
            sandbox3d_rig_label(state,viewport,label);
        }
        henka_ui_rect row;
        if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
        {
            const float half=(row.width-6.0f)*0.5f;
            if (henka_ui_button(state->ui,"native_rig_prev",(henka_ui_rect){row.x,row.y,half,24.0f},"Previous Bone") &&
                state->native_rig_joint>0U)
            {--state->native_rig_joint;sandbox3d_rig_load_form(state,object);}
            if (henka_ui_button(state->ui,"native_rig_next",(henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Next Bone") &&
                state->native_rig_joint+1U<rig->count)
            {++state->native_rig_joint;sandbox3d_rig_load_form(state,object);}
        }
        if (sandbox3d_rig_button(state,viewport,"native_rig_reload_form","Load Selected Bone Values"))
            sandbox3d_rig_load_form(state,object);
    }
    if (!binding)
    {
        sandbox3d_rig_field(state,viewport,"native_rig_name","Name",state->native_rig_name,sizeof(state->native_rig_name));
        sandbox3d_rig_field(state,viewport,"native_rig_parent","Parent index",state->native_rig_parent,sizeof(state->native_rig_parent));
        sandbox3d_rig_field(state,viewport,"native_rig_length","Length",state->native_rig_length,sizeof(state->native_rig_length));
        sandbox3d_rig_label(state,viewport,"Parent: root or earlier zero-based index");
    }
    sandbox3d_rig_field(state,viewport,"native_rig_position",binding?"Pose XYZ":"Rest XYZ",
        state->native_rig_position,sizeof(state->native_rig_position));
    sandbox3d_rig_field(state,viewport,"native_rig_rotation","Quat XYZW",
        state->native_rig_rotation,sizeof(state->native_rig_rotation));
    if (!binding)
    {
        if (sandbox3d_rig_button(state,viewport,"native_rig_add","Append Bone"))
        {
            henka_skeleton candidate={0};
            henka_skeleton_bone bone;
            uint32_t selected=0U;
            henka_result r=henka_skeleton_clone(rig,&candidate);
            if (r==HENKA_SUCCESS)
                r=sandbox3d_rig_read_bone(state,&bone)?
                    henka_skeleton_append(&candidate,&bone,&selected):HENKA_ERROR_INVALID_ARGUMENT;
            if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_set_rig(object,&candidate);
            henka_skeleton_destroy(&candidate);
            if (r==HENKA_SUCCESS) {state->native_rig_joint=selected;sandbox3d_rig_load_form(state,object);}
            sandbox3d_rig_result(state,"Append bone",r);
            return;
        }
        if (rig->count)
        {
            if (sandbox3d_rig_button(state,viewport,"native_rig_replace","Update Selected Bone"))
            {
                henka_skeleton candidate={0};
                henka_skeleton_bone bone;
                henka_result r=henka_skeleton_clone(rig,&candidate);
                if (r==HENKA_SUCCESS)
                    r=sandbox3d_rig_read_bone(state,&bone)?
                        henka_skeleton_replace(&candidate,state->native_rig_joint,&bone):HENKA_ERROR_INVALID_ARGUMENT;
                if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_set_rig(object,&candidate);
                henka_skeleton_destroy(&candidate);
                if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
                sandbox3d_rig_result(state,"Update bone",r);
                return;
            }
            if (sandbox3d_rig_button(state,viewport,"native_rig_remove","Remove Last Bone"))
            {
                henka_skeleton candidate={0};
                henka_result r=henka_skeleton_clone(rig,&candidate);
                if (r==HENKA_SUCCESS) r=henka_skeleton_remove_last(&candidate);
                if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_set_rig(object,&candidate);
                henka_skeleton_destroy(&candidate);
                if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
                sandbox3d_rig_result(state,"Remove bone",r);
                return;
            }
            sandbox3d_rig_field(state,viewport,"native_rig_influences","Influences",
                state->native_rig_influences,sizeof(state->native_rig_influences));
            sandbox3d_rig_label(state,viewport,"Positive count or all; painting retains positive weights.");
            if (sandbox3d_rig_button(state,viewport,"native_rig_bind","Auto Bind Skin"))
            {
                uint32_t influences=0U;
                bool valid;
                if (strcmp(state->native_rig_influences,"all")==0)
                {
                    influences=(uint32_t)rig->count;
                    valid=true;
                }
                else valid=sandbox3d_rig_uint(state->native_rig_influences,&influences);
                const henka_result r=valid && influences?
                    sandbox3d_authoring_object_bind_skin(object,influences):HENKA_ERROR_INVALID_ARGUMENT;
                if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
                sandbox3d_rig_result(state,"Auto bind",r);
                return;
            }
        }
        return;
    }
    if (!rig->count) return;
    if (sandbox3d_rig_button(state,viewport,"native_ik_expand",
        state->native_ik_expanded?"IK Target (collapse)":"IK Target (expand)"))
        state->native_ik_expanded=!state->native_ik_expanded;
    if (state->native_ik_expanded)
    {
        sandbox3d_rig_label(state,viewport,"Selected bone tip is the effector.");
        sandbox3d_rig_field(state,viewport,"native_ik_root","Root index",state->native_ik_root,sizeof(state->native_ik_root));
        sandbox3d_rig_field(state,viewport,"native_ik_target","Target model XYZ",state->native_ik_target,sizeof(state->native_ik_target));
        sandbox3d_rig_field(state,viewport,"native_ik_limit","Rest limit deg",state->native_ik_limit,sizeof(state->native_ik_limit));
        sandbox3d_rig_field(state,viewport,"native_ik_iterations","Solve passes",state->native_ik_iterations,sizeof(state->native_ik_iterations));
        sandbox3d_rig_field(state,viewport,"native_ik_tolerance","Tolerance",state->native_ik_tolerance,sizeof(state->native_ik_tolerance));
        sandbox3d_rig_label(state,viewport,"Passes are per solve; refine again from the visible pose.");
        if (sandbox3d_rig_button(state,viewport,"native_ik_solve",preview?"Refine IK / Preview Pose":"Solve IK / Preview Pose"))
        {
            henka_skeleton_ik_desc d={0};
            d.effector=state->native_rig_joint;
            float degrees=0.0f;
            henka_result r=HENKA_ERROR_INVALID_ARGUMENT;
            henka_skeleton_pose pose={0};
            henka_skeleton_ik_report report={0};
            float* limits=NULL;
            if (sandbox3d_rig_uint(state->native_ik_root,&d.root) &&
                sandbox3d_rig_uint(state->native_ik_iterations,&d.iterations) && d.iterations>0U &&
                sandbox3d_sculpt_parse(state->native_ik_tolerance,&d.tolerance) && d.tolerance>0.0f &&
                sandbox3d_parse_modifier_vector(state->native_ik_target,&d.target) &&
                sandbox3d_sculpt_parse(state->native_ik_limit,&degrees) &&
                degrees>=0.0f && degrees<=180.0f)
            {
                if (rig->count>SIZE_MAX/sizeof(*limits)) r=HENKA_ERROR_LIMIT;
                else
                {
                    limits=henka_malloc(rig->count*sizeof(*limits));
                    if (!limits) r=HENKA_ERROR_OUT_OF_MEMORY;
                    else
                    {
                        for (size_t i=0U;i<rig->count;++i) limits[i]=degrees*(HENKA_PI/180.0f);
                        d.max_rest_angle=limits;d.limit_count=rig->count;
                        r=preview?sandbox3d_authoring_object_get_skin_preview_pose(object,&pose):
                            henka_skeleton_rest_pose(rig,&pose);
                        if (r==HENKA_SUCCESS) r=henka_skeleton_solve_ik(rig,&pose,&d,&pose,&report);
                        if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_preview_skin(object,&pose);
                    }
                }
            }
            henka_free(limits);
            henka_skeleton_pose_destroy(&pose);
            if (r==HENKA_SUCCESS)
            {
                sandbox3d_rig_load_form(state,object);
                const char* reason=report.stop_reason==HENKA_SKELETON_IK_REACHED?"target reached":
                    report.stop_reason==HENKA_SKELETON_IK_STAGNATED?"no further improvement":
                    report.stop_reason==HENKA_SKELETON_IK_OUTPUT_PRECISION?"output precision limit":
                    "requested effort completed; refine if needed";
                sandbox3d_set_statusf(state,!report.reached,false,"IK: %s; residual %.6g (%u iterations).",
                    reason,report.residual,(unsigned)report.iterations);
            }
            else sandbox3d_rig_result(state,"IK preview",r);
            return;
        }
    }
    if (sandbox3d_rig_button(state,viewport,"native_rig_preview","Preview Joint Pose"))
    {
        henka_skeleton_pose pose={0};
        henka_result r=preview?sandbox3d_authoring_object_get_skin_preview_pose(object,&pose):
            henka_skeleton_rest_pose(rig,&pose);
        if (r==HENKA_SUCCESS &&
            !sandbox3d_rig_read_transform(state,&pose.local[state->native_rig_joint])) r=HENKA_ERROR_INVALID_ARGUMENT;
        if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_preview_skin(object,&pose);
        henka_skeleton_pose_destroy(&pose);
        sandbox3d_rig_result(state,"Pose preview",r);
        return;
    }
    if (preview)
    {
        if (sandbox3d_rig_button(state,viewport,"native_rig_reset_joint","Reset Selected Joint to Rest"))
        {
            henka_skeleton_pose pose={0};
            henka_result r=sandbox3d_authoring_object_get_skin_preview_pose(object,&pose);
            if (r==HENKA_SUCCESS)
            {
                pose.local[state->native_rig_joint]=rig->bones[state->native_rig_joint].rest;
                r=sandbox3d_authoring_object_preview_skin(object,&pose);
            }
            henka_skeleton_pose_destroy(&pose);
            if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
            sandbox3d_rig_result(state,"Reset joint",r);
        }
        return;
    }
    const henka_skin_weight_history_info history=henka_skin_binding_get_weight_history_info(binding);
    char history_label[128];
    (void)snprintf(history_label,sizeof(history_label),"Weights: %zu undo / %zu redo",
        history.undo_steps,history.redo_steps);
    sandbox3d_rig_label(state,viewport,history_label);
    (void)snprintf(history_label,sizeof(history_label),"History indices %.2f MiB; active edit %.2f MiB",
        ((double)history.payload_bytes+(double)history.metadata_bytes)/(1024.0*1024.0),
        (double)history.pending_snapshot_bytes/(1024.0*1024.0));
    sandbox3d_rig_label(state,viewport,history_label);
    (void)snprintf(history_label,sizeof(history_label),"All owned influence data %.2f MiB",
        (double)history.influence_block_bytes/(1024.0*1024.0));
    sandbox3d_rig_label(state,viewport,history_label);
    if (!henka_skin_binding_weight_edit_active(binding) &&
        (history.undo_steps || history.redo_steps || history.metadata_bytes))
    {
        if (sandbox3d_rig_button(state,viewport,"native_skin_clear_history",
            state->native_skin_confirm_clear_history?"Confirm Clear Weight History":"Clear Weight History"))
        {
            if (state->native_skin_confirm_clear_history)
            {
                state->native_skin_confirm_clear_history=false;
                sandbox3d_rig_result(state,"Clear weight history",
                    sandbox3d_authoring_object_clear_weight_history(object));
            }
            else state->native_skin_confirm_clear_history=true;
            return;
        }
        if (state->native_skin_confirm_clear_history &&
            sandbox3d_rig_button(state,viewport,"native_skin_keep_history","Keep Weight History"))
            state->native_skin_confirm_clear_history=false;
    }
    else state->native_skin_confirm_clear_history=false;
    if (henka_skin_binding_can_undo_weights(binding) &&
        sandbox3d_rig_button(state,viewport,"native_skin_undo","Undo Weight Edit"))
    {
        sandbox3d_rig_result(state,"Undo weights",sandbox3d_authoring_object_undo_weights(object));
        return;
    }
    if (henka_skin_binding_can_redo_weights(binding) &&
        sandbox3d_rig_button(state,viewport,"native_skin_redo","Redo Weight Edit"))
    {
        sandbox3d_rig_result(state,"Redo weights",sandbox3d_authoring_object_redo_weights(object));
        return;
    }
    sandbox3d_rig_field(state,viewport,"native_rig_radius","Brush radius",state->native_rig_radius,sizeof(state->native_rig_radius));
    sandbox3d_rig_field(state,viewport,"native_rig_strength","Strength 0-1",state->native_rig_strength,sizeof(state->native_rig_strength));
    sandbox3d_rig_field(state,viewport,"native_rig_target","Target 0-1",state->native_rig_target,sizeof(state->native_rig_target));
    sandbox3d_rig_field(state,viewport,"native_skin_spacing","Spacing px",state->native_skin_spacing,sizeof(state->native_skin_spacing));
    sandbox3d_rig_field(state,viewport,"native_skin_work_ms","Work ms/frame",state->native_skin_work_ms,sizeof(state->native_skin_work_ms));
    sandbox3d_rig_label(state,viewport,"Time budget schedules work; it never drops captured samples.");
    if (sandbox3d_rig_button(state,viewport,"native_skin_paint_mode",
        state->native_skin_viewport_paint?"Exit Viewport Weight Paint":"Viewport Weight Paint"))
    {
        state->native_skin_viewport_paint=!state->native_skin_viewport_paint;
        state->native_rig_viewport_select=false;
        state->native_skin_stroke_active=false;
    }
    if (state->native_skin_viewport_paint)
    {
        sandbox3d_rig_label(state,viewport,"Select tool: drag over rest mesh to paint.");
        sandbox3d_rig_label(state,viewport,"Release finishes queued samples as one undo step.");
        sandbox3d_rig_label(state,viewport,"Blue 0 / red 1; X-ray sampled vertex weights.");
        return;
    }
    if (sandbox3d_authoring_object_get_selection_mode(object)!=SANDBOX3D_AUTHORING_SELECTION_VERTEX ||
        sandbox3d_authoring_object_get_selected_component_count(object)!=1U)
    {
        sandbox3d_rig_label(state,viewport,"Select one rest-mesh vertex to paint weights.");
        return;
    }
    const henka_authoring_vertex_id vertex_id=(henka_authoring_vertex_id)
        sandbox3d_authoring_object_get_active_component_id(object);
    const henka_authoring_vertex* vertex=henka_authoring_mesh_get_vertex(
        sandbox3d_authoring_object_get_mesh(object),vertex_id);
    henka_skin_weights weights;
    if (!vertex || henka_skin_binding_get_weights(binding,vertex_id,&weights)!=HENKA_SUCCESS) return;
    for (size_t i=0U;i<weights.count;++i)
    {
        char label[128];
        (void)snprintf(label,sizeof(label),"%s: %.3f",rig->bones[weights.influences[i].bone].name,(double)weights.influences[i].weight);
        sandbox3d_rig_label(state,viewport,label);
    }
    if (sandbox3d_rig_button(state,viewport,"native_rig_paint","Paint Selected Bone Weight"))
    {
        henka_skin_brush brush={0};
        brush.center=vertex->position;brush.bone=state->native_rig_joint;
        size_t changed=0U;
        const henka_result r=sandbox3d_sculpt_parse(state->native_rig_radius,&brush.radius) &&
            sandbox3d_sculpt_parse(state->native_rig_strength,&brush.strength) &&
            sandbox3d_sculpt_parse(state->native_rig_target,&brush.target)?
            sandbox3d_authoring_object_paint_skin(object,&brush,&changed):HENKA_ERROR_INVALID_ARGUMENT;
        sandbox3d_set_statusf(state,r!=HENKA_SUCCESS,false,"Weight brush: %s (%zu vertices changed).",
            henka_result_to_string(r),changed);
    }
}

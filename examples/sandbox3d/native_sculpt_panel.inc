/* Selected-vertex brush dabs use the same scene/render/history preview as
 * the rest of native authoring. Viewport strokes sample the surface visible at frame start. */
static bool sandbox3d_sculpt_parse(const char* text,float* value)
{
    char* end=NULL;
    errno=0;
    *value=strtof(text,&end);
    return end!=text && end && *end=='\0' && errno!=ERANGE && isfinite(*value);
}

static void sandbox3d_draw_morph_name(sandbox3d_state* state,henka_ui_rect viewport)
{
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        bool changed=false;
        (void)henka_ui_label(state->ui,row.x,row.y+6.0f,0.8f,"Morph name");
        (void)henka_ui_text_field(state->ui,"native_morph_name",
            (henka_ui_rect){row.x+90.0f,row.y,row.width-90.0f,24.0f},
            state->native_morph_name,sizeof(state->native_morph_name),&changed);
    }
}

static void sandbox3d_draw_native_sculpt(sandbox3d_state* state,henka_entity entity,
    henka_ui_rect viewport)
{
    sandbox3d_authoring_object* object=state->authoring_object;
    const bool preview=sandbox3d_authoring_object_has_sculpt_preview(object);
    if (!preview && sandbox3d_authoring_object_get_selection_mode(object)!=
        SANDBOX3D_AUTHORING_SELECTION_VERTEX) return;
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"native_sculpt_expand",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_sculpt_expanded || preview?"Sculpt Brush (collapse)":"Sculpt Brush (expand)") &&
        !preview)
        state->native_sculpt_expanded=!state->native_sculpt_expanded;
    if (!state->native_sculpt_expanded && !preview) return;
    if (preview)
    {
        if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
        {
            const float half=(row.width-6.0f)*0.5f;
            if (sandbox3d_model_button(state,"native_sculpt_apply",
                (henka_ui_rect){row.x,row.y,half,24.0f},"Apply Brush"))
            {
                const henka_result result=sandbox3d_authoring_object_commit_preview(object);
                if (result==HENKA_SUCCESS) sandbox3d_mark_generic_modeling_applied(state,entity);
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Sculpt apply: %s",henka_result_to_string(result));
            }
            else if (sandbox3d_model_button(state,"native_sculpt_cancel",
                (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Cancel Brush"))
            {
                const henka_result result=sandbox3d_authoring_object_cancel_preview(object);
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Sculpt cancel: %s",henka_result_to_string(result));
            }
        }
        if (!state->sculpt_capture.active && sandbox3d_authoring_object_has_sculpt_preview(object))
        {
            sandbox3d_draw_morph_name(state,viewport);
            if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f &&
                sandbox3d_model_button(state,"native_sculpt_preset",
                    (henka_ui_rect){row.x,row.y,row.width,24.0f},"Save New Morph"))
            {
                const henka_result result=sandbox3d_authoring_object_save_sculpt_preset(object,
                    henka_engine_get_user_data_base_path(state->engine),state->native_morph_name);
                if (result==HENKA_SUCCESS)
                    sandbox3d_set_statusf(state,false,false,"Saved %s.hmrp in user data.",state->native_morph_name);
                else sandbox3d_set_statusf(state,true,false,"Use a new morph name. Save failed: %s",
                    henka_result_to_string(result));
            }
        }
        return;
    }
    if (state->modeling_operator.active || sandbox3d_authoring_object_has_preview(object))
        return;
    sandbox3d_sculpt_capture* stroke=&state->sculpt_capture;
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"sculpt_input_mode",(henka_ui_rect){row.x,row.y,row.width,24},
            stroke->viewport ? "Brush: Viewport" : "Brush: Selection"))
    {
        stroke->viewport=!stroke->viewport;
        sandbox3d_sculpt_finish(stroke);
    }
    if (sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
        (void)henka_ui_label(state->ui,row.x,row.y+5.0f,0.8f,
            stroke->viewport ? (stroke->armed ? "Drag on mesh. Esc cancels." : "Choose a brush, then drag.") :
            "One dab per selected vertex");
    if (!stroke->viewport && !sandbox3d_authoring_object_get_selected_component_count(object)) return;
    if (!state->native_sculpt_radius[0])
        (void)snprintf(state->native_sculpt_radius,sizeof(state->native_sculpt_radius),"1");
    if (!state->native_sculpt_strength[0])
        (void)snprintf(state->native_sculpt_strength,sizeof(state->native_sculpt_strength),"0.1");
    const char* field_ids[]={"native_sculpt_radius","native_sculpt_strength"};
    const char* field_labels[]={"Radius","Strength 0-1"};
    char* fields[]={state->native_sculpt_radius,state->native_sculpt_strength};
    for (size_t i=0U;i<2U;++i)
    {
        if (!sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) || row.width<180.0f)
            continue;
        bool changed=false;
        (void)henka_ui_label(state->ui,row.x,row.y+6.0f,0.8f,field_labels[i]);
        (void)henka_ui_text_field(state->ui,field_ids[i],
            (henka_ui_rect){row.x+90.0f,row.y,row.width-90.0f,24.0f},
            fields[i],sizeof(state->native_sculpt_radius),&changed);
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"native_sculpt_features",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_sculpt_allow_features?"Feature protection: Off":"Feature protection: On"))
        state->native_sculpt_allow_features=!state->native_sculpt_allow_features;
    if (sandbox3d_details_flow_next_row(state,viewport,22.0f,1U,&row))
        (void)henka_ui_label(state->ui,row.x,row.y+4.0f,0.8f,"Symmetry (local origin)");
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const uint32_t axes[]={HENKA_AUTHORING_SCULPT_SYMMETRY_X,
            HENKA_AUTHORING_SCULPT_SYMMETRY_Y,HENKA_AUTHORING_SCULPT_SYMMETRY_Z};
        const char* ids[]={"sculpt_symmetry_x","sculpt_symmetry_y","sculpt_symmetry_z"};
        const char* enabled[]={"X: On","Y: On","Z: On"};
        const char* disabled[]={"X: Off","Y: Off","Z: Off"};
        const float width=(row.width-12.0f)/3.0f;
        for (size_t i=0U;i<3U;++i)
        {
            const bool on=(state->native_sculpt_symmetry_axes&axes[i])!=0U;
            if (sandbox3d_model_button(state,ids[i],
                    (henka_ui_rect){row.x+(float)i*(width+6.0f),row.y,width,24.0f},
                    on?enabled[i]:disabled[i]) && !stroke->active && !stroke->live)
            {
                state->native_sculpt_symmetry_axes^=axes[i];
                /* Any already armed brush must acquire the new explicit
                 * symmetry options on its next arm, never during a stroke. */
                sandbox3d_sculpt_finish(stroke);
            }
        }
    }
    static const struct
    {
        const char* id;
        const char* label;
        henka_authoring_sculpt_mode mode;
        henka_vec3 direction;
    } brushes[]={
        {"sculpt_inflate","Inflate",HENKA_AUTHORING_SCULPT_INFLATE,{0,0,0}},
        {"sculpt_deflate","Deflate",HENKA_AUTHORING_SCULPT_INFLATE,{0,0,-1}},
        {"sculpt_smooth","Smooth",HENKA_AUTHORING_SCULPT_SMOOTH,{0,0,0}},
        {"sculpt_flat_x","Flatten X",HENKA_AUTHORING_SCULPT_FLATTEN,{1,0,0}},
        {"sculpt_flat_y","Flatten Y",HENKA_AUTHORING_SCULPT_FLATTEN,{0,1,0}},
        {"sculpt_flat_z","Flatten Z",HENKA_AUTHORING_SCULPT_FLATTEN,{0,0,1}},
        {"sculpt_pull_nx","Pull -X",HENKA_AUTHORING_SCULPT_GRAB,{-1,0,0}},
        {"sculpt_pull_px","Pull +X",HENKA_AUTHORING_SCULPT_GRAB,{1,0,0}},
        {"sculpt_pull_ny","Pull -Y",HENKA_AUTHORING_SCULPT_GRAB,{0,-1,0}},
        {"sculpt_pull_py","Pull +Y",HENKA_AUTHORING_SCULPT_GRAB,{0,1,0}},
        {"sculpt_pull_nz","Pull -Z",HENKA_AUTHORING_SCULPT_GRAB,{0,0,-1}},
        {"sculpt_pull_pz","Pull +Z",HENKA_AUTHORING_SCULPT_GRAB,{0,0,1}},
        {"sculpt_pinch","Pinch",HENKA_AUTHORING_SCULPT_PINCH,{0,0,0}},
        {"sculpt_spread","Spread",HENKA_AUTHORING_SCULPT_SPREAD,{0,0,0}},
        {"sculpt_relax","Relax",HENKA_AUTHORING_SCULPT_RELAX,{0,0,0}},
        {"sculpt_polish","Polish",HENKA_AUTHORING_SCULPT_POLISH,{0,0,0}},
        {"sculpt_crease","Crease",HENKA_AUTHORING_SCULPT_CREASE,{0,0,0}},
        {"sculpt_ridge","Ridge",HENKA_AUTHORING_SCULPT_RIDGE,{0,0,0}},
        {"sculpt_twist_nx","Twist -X",HENKA_AUTHORING_SCULPT_TWIST,{-1,0,0}},
        {"sculpt_twist_px","Twist +X",HENKA_AUTHORING_SCULPT_TWIST,{1,0,0}},
        {"sculpt_twist_ny","Twist -Y",HENKA_AUTHORING_SCULPT_TWIST,{0,-1,0}},
        {"sculpt_twist_py","Twist +Y",HENKA_AUTHORING_SCULPT_TWIST,{0,1,0}},
        {"sculpt_twist_nz","Twist -Z",HENKA_AUTHORING_SCULPT_TWIST,{0,0,-1}},
        {"sculpt_twist_pz","Twist +Z",HENKA_AUTHORING_SCULPT_TWIST,{0,0,1}},
        {"sculpt_trim_nx","Trim -X",HENKA_AUTHORING_SCULPT_TRIM,{-1,0,0}},
        {"sculpt_trim_px","Trim +X",HENKA_AUTHORING_SCULPT_TRIM,{1,0,0}},
        {"sculpt_trim_ny","Trim -Y",HENKA_AUTHORING_SCULPT_TRIM,{0,-1,0}},
        {"sculpt_trim_py","Trim +Y",HENKA_AUTHORING_SCULPT_TRIM,{0,1,0}},
        {"sculpt_trim_nz","Trim -Z",HENKA_AUTHORING_SCULPT_TRIM,{0,0,-1}},
        {"sculpt_trim_pz","Trim +Z",HENKA_AUTHORING_SCULPT_TRIM,{0,0,1}}
    };
    const size_t brush_count=sizeof(brushes)/sizeof(brushes[0]);
    for (size_t i=0U;i<brush_count;i+=2U)
    {
        if (!sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) || row.width<180.0f)
            continue;
        const float half=(row.width-6.0f)*0.5f;
        for (size_t j=0U;j<2U && i+j<brush_count;++j)
        {
            const size_t k=i+j;
            if (!sandbox3d_model_button(state,brushes[k].id,
                (henka_ui_rect){row.x+(float)j*(half+6.0f),row.y,half,24.0f},brushes[k].label))
                continue;
            float radius,strength;
            if (!sandbox3d_sculpt_parse(state->native_sculpt_radius,&radius) ||
                !sandbox3d_sculpt_parse(state->native_sculpt_strength,&strength) ||
                radius<=0.0f || strength<=0.0f || strength>1.0f)
            {
                sandbox3d_set_status(state,true,"Enter a positive radius and strength above 0 through 1.");
                return;
            }
            henka_authoring_sculpt_dab dab={0};
            dab.radius=radius;
            dab.strength=strength;
            dab.preserve_features=!state->native_sculpt_allow_features;
            dab.mode=brushes[k].mode;
            dab.direction=brushes[k].direction;
            if (dab.mode==HENKA_AUTHORING_SCULPT_INFLATE)
                dab.strength=radius*strength*(dab.direction.z<0.0f ? -1.0f : 1.0f);
            else if (dab.mode==HENKA_AUTHORING_SCULPT_GRAB)
                dab.direction=henka_vec3_scale(dab.direction,radius);
            if (stroke->viewport)
            {
                /* Component hotkeys leave their gizmo selected. A viewport
                 * brush must acquire Select before advertising a live drag. */
                if (state->project_ink || !sandbox3d_try_arm_surface_tool(state))
                {
                    sandbox3d_set_status(state,true,"Finish the active tool before starting a sculpt stroke.");
                    return;
                }
                sandbox3d_sculpt_finish(stroke);
                stroke->symmetry_axes=state->native_sculpt_symmetry_axes;
                stroke->admitted=henka_authoring_mesh_sculpt_capacity_with_symmetry(
                    sandbox3d_authoring_object_get_mesh(object),stroke->symmetry_axes);
                stroke->owner=sandbox3d_authoring_object_get_entity(object);
                stroke->revision=sandbox3d_authoring_object_get_geometry_revision(object);
                stroke->brush=dab;
                stroke->armed=true;
                stroke->active=false;
                if (state->observe_modeling)
                    printf("MODEL_SCULPT %llu armed owner=%u revision=%llu brush=%s radius=%.6g strength=%.6g preserve=%d capacity=%zu symmetry=%u select=%d\n",
                        (unsigned long long)henka_engine_get_frame_index(state->engine),(unsigned)stroke->owner,
                        (unsigned long long)stroke->revision,brushes[k].id,(double)dab.radius,(double)dab.strength,
                        (int)dab.preserve_features,stroke->admitted,(unsigned int)stroke->symmetry_axes,
                        (int)(state->viewport_tool==SANDBOX3D_VIEWPORT_TOOL_SELECT));
                sandbox3d_set_status(state,false,"Drag on the mesh to preview. Release, then apply or cancel.");
                return;
            }
            henka_authoring_sculpt_report report;
            const henka_result result=sandbox3d_authoring_object_preview_selected_sculpt_with_symmetry(
                object,&dab,state->native_sculpt_symmetry_axes,&report);
            if (result==HENKA_SUCCESS && !report.changed_vertices)
                sandbox3d_set_status(state,false,"Brush had no eligible displacement; inspect radius and feature protection.");
            else
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Sculpt preview: %s (%zu dabs, %zu vertices).",henka_result_to_string(result),report.applied_dabs,
                    report.changed_vertices);
            return;
        }
    }
    if (!stroke->active)
    {
        sandbox3d_draw_morph_name(state,viewport);
        if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f &&
            sandbox3d_model_button(state,"native_sculpt_load",
                (henka_ui_rect){row.x,row.y,row.width,24.0f},"Preview Saved Morph"))
        {
            const henka_result result=sandbox3d_authoring_object_preview_sculpt_preset(object,
                henka_engine_get_user_data_base_path(state->engine),state->native_morph_name);
            if (result==HENKA_SUCCESS) sandbox3d_sculpt_finish(stroke);
            sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                "Morph preview: %s",henka_result_to_string(result));
        }
    }
}

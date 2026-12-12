/* Selected-vertex brush dabs use the same scene/render/history preview as
 * the rest of native authoring. No pointer-capture or alternate geometry state. */
static bool sandbox3d_sculpt_parse(const char* text,float* value)
{
    char* end=NULL;
    errno=0;
    *value=strtof(text,&end);
    return end!=text && end && *end=='\0' && errno!=ERANGE && isfinite(*value);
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
        henka_ui_button(state->ui,"native_sculpt_expand",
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
            if (henka_ui_button(state->ui,"native_sculpt_apply",
                (henka_ui_rect){row.x,row.y,half,24.0f},"Apply Brush"))
            {
                const henka_result result=sandbox3d_authoring_object_commit_preview(object);
                if (result==HENKA_SUCCESS) sandbox3d_mark_generic_modeling_applied(state,entity);
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Sculpt apply: %s",henka_result_to_string(result));
            }
            else if (henka_ui_button(state->ui,"native_sculpt_cancel",
                (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Cancel Brush"))
            {
                const henka_result result=sandbox3d_authoring_object_cancel_preview(object);
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Sculpt cancel: %s",henka_result_to_string(result));
            }
        }
        return;
    }
    if (state->modeling_operator.active || sandbox3d_authoring_object_has_preview(object))
        return;
    if (sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
        (void)henka_ui_label(state->ui,row.x,row.y+5.0f,0.8f,
            "Triangle mesh; select one brush-center vertex");
    if (sandbox3d_authoring_object_get_selected_component_count(object)!=1U) return;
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
        henka_ui_button(state->ui,"native_sculpt_features",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_sculpt_allow_features?"Feature protection: Off":"Feature protection: On"))
        state->native_sculpt_allow_features=!state->native_sculpt_allow_features;
    const char* labels[]={"Inflate","Deflate","Smooth","Flatten X","Flatten Y","Flatten Z",
        "Pull -X","Pull +X","Pull -Y","Pull +Y","Pull -Z","Pull +Z"};
    const char* ids[]={"sculpt_inflate","sculpt_deflate","sculpt_smooth","sculpt_flat_x",
        "sculpt_flat_y","sculpt_flat_z","sculpt_pull_nx","sculpt_pull_px","sculpt_pull_ny",
        "sculpt_pull_py","sculpt_pull_nz","sculpt_pull_pz"};
    const henka_vec3 directions[]={{0,0,0},{0,0,0},{0,0,0},{1,0,0},{0,1,0},{0,0,1},
        {-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}};
    for (size_t i=0U;i<12U;i+=2U)
    {
        if (!sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) || row.width<180.0f)
            continue;
        const float half=(row.width-6.0f)*0.5f;
        for (size_t j=0U;j<2U;++j)
        {
            const size_t k=i+j;
            if (!henka_ui_button(state->ui,ids[k],
                (henka_ui_rect){row.x+(float)j*(half+6.0f),row.y,half,24.0f},labels[k]))
                continue;
            const henka_authoring_mesh* mesh=sandbox3d_authoring_object_get_mesh(object);
            const henka_authoring_vertex* vertex=henka_authoring_mesh_get_vertex(mesh,
                (henka_authoring_vertex_id)sandbox3d_authoring_object_get_active_component_id(object));
            float radius,strength;
            if (!vertex || !sandbox3d_sculpt_parse(state->native_sculpt_radius,&radius) ||
                !sandbox3d_sculpt_parse(state->native_sculpt_strength,&strength) ||
                radius<=0.0f || strength<=0.0f || strength>1.0f)
            {
                sandbox3d_set_status(state,true,"Select one vertex and enter a positive radius and strength.");
                return;
            }
            henka_authoring_sculpt_dab dab={0};
            dab.center=vertex->position;
            dab.radius=radius;
            dab.strength=strength;
            dab.preserve_features=!state->native_sculpt_allow_features;
            dab.direction=directions[k];
            if (k<2U)
            {
                dab.mode=HENKA_AUTHORING_SCULPT_INFLATE;
                dab.strength=radius*strength*(k==0U?1.0f:-1.0f);
            }
            else if (k==2U) dab.mode=HENKA_AUTHORING_SCULPT_SMOOTH;
            else if (k<6U) dab.mode=HENKA_AUTHORING_SCULPT_FLATTEN;
            else
            {
                dab.mode=HENKA_AUTHORING_SCULPT_GRAB;
                dab.direction=henka_vec3_scale(dab.direction,radius*strength);
                dab.strength=1.0f;
            }
            henka_authoring_sculpt_report report;
            const henka_result result=sandbox3d_authoring_object_preview_sculpt(object,&dab,1U,&report);
            if (result==HENKA_SUCCESS && !report.changed_vertices)
                sandbox3d_set_status(state,false,"Brush had no eligible displacement; inspect radius and feature protection.");
            else
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Sculpt preview: %s (%zu vertices).",henka_result_to_string(result),
                    report.changed_vertices);
            return;
        }
    }
}

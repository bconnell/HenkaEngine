#define SANDBOX3D_UV_ATLAS_MAX_LINES 2048U

/* Clip in UV space before mapping to UI pixels. This keeps imported
 * out-of-range UVs from drawing into unrelated editor controls. */
static bool sandbox3d_uv_atlas_clip(henka_vec2 a,henka_vec2 b,henka_vec2* out_a,henka_vec2* out_b)
{
    const double x=a.x,y=a.y,dx=(double)b.x-a.x,dy=(double)b.y-a.y;
    const double p[4]={-dx,dx,-dy,dy},q[4]={x,1-x,y,1-y};
    double lo=0,hi=1;
    for (size_t k=0;k<4U;++k)
    {
        if (p[k]==0) {if (q[k]<0) return false;continue;}
        const double t=q[k]/p[k];
        if (p[k]<0) lo=fmax(lo,t);else hi=fmin(hi,t);
        if (lo>hi) return false;
    }
    *out_a=(henka_vec2){(float)fmin(1,fmax(0,x+lo*dx)),(float)fmin(1,fmax(0,y+lo*dy))};
    *out_b=(henka_vec2){(float)fmin(1,fmax(0,x+hi*dx)),(float)fmin(1,fmax(0,y+hi*dy))};
    return true;
}

static henka_vec2 sandbox3d_uv_atlas_screen(henka_ui_rect rect,henka_vec2 uv)
{
    return (henka_vec2){rect.x+uv.x*rect.width,rect.y+(1-uv.y)*rect.height};
}

static bool sandbox3d_uv_atlas_hit(const henka_authoring_face* face,henka_vec2 point)
{
    bool inside=false;
    for (size_t i=0;i<face->corner_count;++i)
    {
        const henka_vec2 a=face->uvs[i],b=face->uvs[(i+1U)%face->corner_count];
        if ((a.y>point.y)!=(b.y>point.y))
        {
            const double x=(double)a.x+((double)point.y-a.y)*((double)b.x-a.x)/((double)b.y-a.y);
            if (point.x<x) inside=!inside;
        }
    }
    return inside;
}

static void sandbox3d_uv_preview_transform(sandbox3d_state* state, henka_vec2 pivot,
    bool island, henka_vec2 scale, float angle, henka_vec2 translation)
{
    if (state->modeling_operator.active ||
        sandbox3d_authoring_object_has_preview(state->authoring_object)) return;
    henka_result result = sandbox3d_modeling_operator_begin(&state->modeling_operator,
        state->authoring_object, island ? SANDBOX3D_MODELING_OPERATOR_UV_ISLAND_TRANSFORM :
        SANDBOX3D_MODELING_OPERATOR_UV_TRANSFORM);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_modeling_operator_set_uv_affine(&state->modeling_operator,
            scale, angle, pivot, translation);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_modeling_operator_preview(&state->modeling_operator, 0.0f, false, false);
    if (result != HENKA_SUCCESS && state->modeling_operator.active)
        (void)sandbox3d_modeling_operator_cancel(&state->modeling_operator);
    sandbox3d_set_statusf(state, result != HENKA_SUCCESS, false,
        "UV affine preview: %s. Use UV Apply or Cancel.", henka_result_to_string(result));
}

static void sandbox3d_uv_atlas_preview_affine(sandbox3d_state* state,
    bool island, henka_vec2 scale, float angle, henka_vec2 translation)
{
    sandbox3d_uv_preview_transform(state, (henka_vec2){0.5f, 0.5f}, island, scale, angle, translation);
}

static void sandbox3d_draw_native_uv_affine_controls(sandbox3d_state* state, henka_ui_rect viewport)
{
    const char* ids[] = {"uv_affine_u_minus", "uv_affine_u_plus", "uv_affine_v_minus",
        "uv_affine_v_plus", "uv_affine_rotate_minus", "uv_affine_rotate_plus",
        "uv_affine_mirror_u", "uv_affine_mirror_v", "uv_affine_scale_down", "uv_affine_scale_up"};
    const char* labels[] = {"U -0.05", "U +0.05", "V -0.05", "V +0.05",
        "Rotate -15", "Rotate +15", "Mirror U", "Mirror V", "Scale 90%", "Scale 110%"};
    const henka_vec2 offsets[] = {{-0.05f,0},{0.05f,0},{0,-0.05f},{0,0.05f},
        {0,0},{0,0},{0,0},{0,0},{0,0},{0,0}};
    const henka_vec2 scales[] = {{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},
        {-1,1},{1,-1},{0.9f,0.9f},{1.1f,1.1f}};
    const float angles[] = {0,0,0,0,-0.261799388f,0.261799388f,0,0,0,0};
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state, viewport, 24.0f, 1U, &row))
        (void)henka_ui_label(state->ui, row.x, row.y + 5.0f, 0.8f,
            "Island transforms (tile center pivot)");
    if (state->modeling_operator.active ||
        sandbox3d_authoring_object_has_preview(state->authoring_object) ||
        sandbox3d_authoring_object_get_selected_component_count(state->authoring_object) != 1U)
        return;
    for (size_t i = 0U; i < 10U; i += 2U)
    {
        if (!sandbox3d_details_flow_next_row(state, viewport, 28.0f, 1U, &row) ||
            row.width < 180.0f) continue;
        const float half = (row.width - 6.0f) * 0.5f;
        for (size_t j = 0U; j < 2U; ++j)
        {
            if (sandbox3d_model_button(state, ids[i+j],
                (henka_ui_rect){row.x + (float)j * (half + 6.0f), row.y, half, 24.0f},
                labels[i+j]))
                sandbox3d_uv_atlas_preview_affine(state, true, scales[i+j], angles[i+j], offsets[i+j]);
        }
    }
    if (sandbox3d_details_flow_next_row(state, viewport, 28.0f, 1U, &row) &&
        row.width >= 180.0f)
    {
        const float half = (row.width - 6.0f) * 0.5f;
        if (sandbox3d_model_button(state, "uv_affine_face_rotate",
            (henka_ui_rect){row.x,row.y,half,24.0f}, "Face +90"))
            sandbox3d_uv_atlas_preview_affine(state, false, (henka_vec2){1,1},
                1.570796327f, (henka_vec2){0,0});
        if (sandbox3d_model_button(state, "uv_affine_face_mirror",
            (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f}, "Face Mirror U"))
            sandbox3d_uv_atlas_preview_affine(state, false, (henka_vec2){-1,1},
                0, (henka_vec2){0,0});
    }
}

static void sandbox3d_draw_native_uv_preview_actions(sandbox3d_state* state,henka_ui_rect viewport,bool near_component)
{
    if (!state->modeling_operator.active ||
        !sandbox3d_modeling_operator_is_uv(state->modeling_operator.kind) ||
        state->modeling_operator.object!=state->authoring_object ||
        !sandbox3d_authoring_object_has_preview(state->authoring_object))
        return;
    henka_ui_rect row;
    if (!sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) || row.width<150.0f) return;
    const float half=(row.width-6.0f)*0.5f;
    if (sandbox3d_model_button(state,near_component?"uv_component_apply":"uv_atlas_apply",
        (henka_ui_rect){row.x,row.y,half,24.0f},"Apply UV"))
    {
        const henka_result r=sandbox3d_modeling_operator_commit(&state->modeling_operator);
        if (r==HENKA_SUCCESS)
            sandbox3d_mark_generic_modeling_applied(state,
                sandbox3d_authoring_object_get_entity(state->authoring_object));
        sandbox3d_set_statusf(state,r!=HENKA_SUCCESS,false,"UV apply: %s",henka_result_to_string(r));
    }
    else if (sandbox3d_model_button(state,near_component?"uv_component_cancel":"uv_atlas_cancel",
        (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Cancel UV"))
    {
        const henka_result r=sandbox3d_modeling_operator_cancel(&state->modeling_operator);
        sandbox3d_set_statusf(state,r!=HENKA_SUCCESS,false,"UV cancel: %s",henka_result_to_string(r));
    }
}

static void sandbox3d_draw_native_uv_harmonic_control(sandbox3d_state* state,henka_ui_rect viewport)
{
    henka_ui_rect row;
    if (!sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) || row.width<150.0f)
        return;
    if (sandbox3d_model_button(state,"uv_atlas_unwrap_harmonic",
        (henka_ui_rect){row.x,row.y,row.width,24.0f},"Unwrap Curved Chart") &&
        !state->modeling_operator.active &&
        !sandbox3d_authoring_object_has_preview(state->authoring_object) &&
        sandbox3d_authoring_object_get_selected_component_count(state->authoring_object)==1U)
    {
        const henka_result r=sandbox3d_preview_authoring_uv(state,
            SANDBOX3D_MODELING_OPERATOR_UV_UNWRAP_HARMONIC,
            SANDBOX3D_MODELING_OPERATOR_AXIS_NONE,0.02f);
        sandbox3d_set_statusf(state,r!=HENKA_SUCCESS,false,
            "Harmonic unwrap: %s. Requires a seam-bounded triangular disk.",
            henka_result_to_string(r));
    }
}

static void sandbox3d_uv_atlas_component_mode(sandbox3d_state* state,henka_ui_rect viewport)
{
    const henka_entity owner=sandbox3d_authoring_object_get_entity(state->authoring_object);
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(state->authoring_object);
    const henka_authoring_face_id selected=sandbox3d_authoring_object_get_selected_face(state->authoring_object);
    if (state->native_uv_component_owner!=owner ||
        state->native_uv_component_revision!=revision ||
        state->native_uv_component_face!=selected ||
        sandbox3d_authoring_object_get_selected_component_count(state->authoring_object)!=1U)
        state->native_uv_component_selected=false;
    state->native_uv_component_owner=owner;
    state->native_uv_component_revision=revision;
    henka_ui_rect row;
    const bool busy=state->modeling_operator.active ||
        sandbox3d_authoring_object_has_preview(state->authoring_object);
    const char* labels[]={"Pick: Face","Pick: UV Corner","Pick: UV Edge"};
    if (state->native_uv_component_mode>2U) state->native_uv_component_mode=0U;
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"uv_atlas_component_mode",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            labels[state->native_uv_component_mode]) && !busy)
    {
        state->native_uv_component_mode=(state->native_uv_component_mode+1U)%3U;
        state->native_uv_component_selected=false;
        (void)snprintf(state->native_uv_component_u,sizeof(state->native_uv_component_u),"0.05");
        (void)snprintf(state->native_uv_component_v,sizeof(state->native_uv_component_v),"0");
    }
}

static double sandbox3d_uv_atlas_distance2(henka_vec2 mouse,henka_vec2 a,henka_vec2 b)
{
    const double dx=(double)b.x-a.x,dy=(double)b.y-a.y;
    const double length=dx*dx+dy*dy;
    const double t=length>0?fmin(1.0,fmax(0.0,
        (((double)mouse.x-a.x)*dx+((double)mouse.y-a.y)*dy)/length)):0.0;
    const double x=(double)mouse.x-a.x-t*dx,y=(double)mouse.y-a.y-t*dy;
    return x*x+y*y;
}

static void sandbox3d_uv_atlas_pick_component(const henka_authoring_face* face,
    henka_authoring_face_id preferred,henka_ui_rect rect,henka_vec2 mouse,bool edge,
    henka_authoring_face_id* hit,size_t* hit_corner,double* best)
{
    for (size_t i=0U;i<face->corner_count;++i)
    {
        henka_vec2 a=face->uvs[i],b=a;
        if (edge)
        {
            if (!sandbox3d_uv_atlas_clip(a,face->uvs[(i+1U)%face->corner_count],&a,&b))
                continue;
        }
        else if (a.x<0.0f || a.x>1.0f || a.y<0.0f || a.y>1.0f) continue;
        const double distance=sandbox3d_uv_atlas_distance2(mouse,
            sandbox3d_uv_atlas_screen(rect,a),sandbox3d_uv_atlas_screen(rect,b));
        if (distance>49.0) continue;
        const bool preferred_face=face->id==preferred,preferred_hit=*hit==preferred;
        const bool tie=distance==*best &&
            (preferred_face!=preferred_hit?preferred_face:
                (face->id<*hit || (face->id==*hit && i<*hit_corner)));
        if (*hit==HENKA_AUTHORING_INVALID_ID || distance<*best || tie)
        {
            *best=distance;
            *hit=face->id;
            *hit_corner=i;
        }
    }
}

static void sandbox3d_uv_atlas_mark_component(sandbox3d_state* state,
    const henka_authoring_mesh* mesh,henka_ui_rect rect)
{
    if (!state->native_uv_component_selected || !state->native_uv_component_mode) return;
    const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,state->native_uv_component_face);
    const size_t k=state->native_uv_component_corner;
    if (!f || k>=f->corner_count) return;
    henka_vec2 a=f->uvs[k],b;
    const henka_vec4 color={0.35f,1.0f,0.55f,1.0f};
    if (state->native_uv_component_mode==2U)
    {
        if (sandbox3d_uv_atlas_clip(a,f->uvs[(k+1U)%f->corner_count],&a,&b))
            (void)henka_ui_overlay_line(state->ui,sandbox3d_uv_atlas_screen(rect,a),
                sandbox3d_uv_atlas_screen(rect,b),3.0f,color);
    }
    else if (a.x>=0.0f && a.x<=1.0f && a.y>=0.0f && a.y<=1.0f)
    {
        const henka_vec2 p=sandbox3d_uv_atlas_screen(rect,a);
        (void)henka_ui_overlay_rect(state->ui,(henka_ui_rect){
            fminf(rect.x+rect.width-6.0f,fmaxf(rect.x,p.x-3.0f)),
            fminf(rect.y+rect.height-6.0f,fmaxf(rect.y,p.y-3.0f)),6.0f,6.0f},color);
    }
}

static bool sandbox3d_uv_read_offset(const sandbox3d_state* state,henka_vec2* offset)
{
    return sandbox3d_uv_atlas_parse_float(state->native_uv_component_u,&offset->x) &&
        sandbox3d_uv_atlas_parse_float(state->native_uv_component_v,&offset->y) &&
        (offset->x!=0.0f || offset->y!=0.0f);
}

static void sandbox3d_draw_uv_offset_fields(sandbox3d_state* state,henka_ui_rect viewport)
{
    henka_ui_rect row;
    const char* fields[]={"uv_component_u","uv_component_v"};
    const char* labels[]={"U offset","V offset"};
    char* values[]={state->native_uv_component_u,state->native_uv_component_v};
    for (size_t i=0U;i<2U;++i)
    {
        if (!sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) || row.width<150.0f) continue;
        bool changed=false;
        (void)henka_ui_label(state->ui,row.x,row.y+5.0f,0.8f,labels[i]);
        (void)henka_ui_text_field(state->ui,fields[i],
            (henka_ui_rect){row.x+70.0f,row.y,row.width-70.0f,24.0f},values[i],
            sizeof(state->native_uv_component_u),&changed);
    }
}

/* Resolve bounds only on demand. Buttons fill the draft without publishing a
 * mesh, so a later preview can combine alignment with other numeric edits. */
static void sandbox3d_uv_anchor_controls(sandbox3d_state* state, henka_ui_rect viewport)
{
    static const char* const labels[][2] = {
        {"Face Pivot","Island Pivot"}, {"Center Face","Center Island"},
        {"Face Left","Island Left"}, {"Face Right","Island Right"},
        {"Face Bottom","Island Bottom"}, {"Face Top","Island Top"}
    };
    static const char* const ids[][2] = {
        {"uv_face_pivot","uv_island_pivot"}, {"uv_face_center","uv_island_center"},
        {"uv_face_left","uv_island_left"}, {"uv_face_right","uv_island_right"},
        {"uv_face_bottom","uv_island_bottom"}, {"uv_face_top","uv_island_top"}
    };
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state,viewport,24,1U,&row))
        (void)henka_ui_label(state->ui,row.x,row.y+5,0.8f,"Fill pivot or tile offsets");
    for (size_t i=0; i<sizeof(labels)/sizeof(labels[0]); ++i)
    {
        if (!sandbox3d_details_flow_next_row(state,viewport,28,1U,&row) || row.width<180) continue;
        const float half=(row.width-6)*0.5f;
        for (size_t j=0; j<2; ++j)
        {
            if (!sandbox3d_model_button(state,ids[i][j],
                (henka_ui_rect){row.x+(float)j*(half+6),row.y,half,24},labels[i][j])) continue;
            henka_vec2 low,high;
            if (henka_authoring_mesh_get_uv_bounds(
                sandbox3d_authoring_object_get_mesh(state->authoring_object),
                sandbox3d_authoring_object_get_selected_face(state->authoring_object),
                j==1U,&low,&high)!=HENKA_SUCCESS)
            {
                sandbox3d_set_status(state,true,"Could not measure the selected UV region.");
                continue;
            }
            sandbox3d_uv_transform_fields* f=&state->native_uv_numeric;
            const double u=((double)low.x+high.x)*0.5;
            const double v=((double)low.y+high.y)*0.5;
            if (i==0)
            {
                (void)snprintf(f->pivot_u,sizeof(f->pivot_u),"%.9g",u);
                (void)snprintf(f->pivot_v,sizeof(f->pivot_v),"%.9g",v);
            }
            else
            {
                if (i<=3)
                    (void)snprintf(f->offset_u,sizeof(f->offset_u),"%.9g",
                        i==1 ? 0.5-u : (i==2 ? -(double)low.x : 1.0-high.x));
                if (i==1 || i>=4)
                    (void)snprintf(f->offset_v,sizeof(f->offset_v),"%.9g",
                        i==1 ? 0.5-v : (i==4 ? -(double)low.y : 1.0-high.y));
            }
        }
    }
}

static void sandbox3d_draw_uv_numeric(sandbox3d_state* state, henka_ui_rect viewport)
{
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state, viewport, 28.0f, 1U, &row) &&
        sandbox3d_model_button(state, "uv_numeric_toggle",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_uv_numeric_expanded ? "Numeric Transform (close)" : "Numeric Transform"))
        state->native_uv_numeric_expanded = !state->native_uv_numeric_expanded;
    if (!state->native_uv_numeric_expanded) return;

    sandbox3d_uv_transform_fields* f = &state->native_uv_numeric;
    const bool reset = sandbox3d_details_flow_next_row(state, viewport, 28.0f, 1U, &row) &&
         sandbox3d_model_button(state, "uv_numeric_reset",
             (henka_ui_rect){row.x,row.y,row.width,24.0f}, "Reset Values");
    if (!state->native_uv_numeric_initialized || reset)
    {
        *f = (sandbox3d_uv_transform_fields){"1","1","0","0.5","0.5","0","0"};
        state->native_uv_numeric_initialized = true;
    }
    sandbox3d_uv_anchor_controls(state,viewport);
    const char* labels[] = {"Scale U","Scale V","Degrees","Pivot U","Pivot V","Offset U","Offset V"};
    const char* ids[] = {"uv_scale_u","uv_scale_v","uv_degrees","uv_pivot_u","uv_pivot_v",
        "uv_numeric_offset_u","uv_numeric_offset_v"};
    char* fields[] = {f->scale_u,f->scale_v,f->degrees,f->pivot_u,f->pivot_v,f->offset_u,f->offset_v};
    for (size_t i = 0; i < sizeof(fields)/sizeof(fields[0]); ++i)
    {
        if (!sandbox3d_details_flow_next_row(state, viewport, 28.0f, 1U, &row) || row.width < 150) continue;
        bool changed = false;
        (void)henka_ui_label(state->ui,row.x,row.y+5,0.8f,labels[i]);
        (void)henka_ui_text_field(state->ui,ids[i],
            (henka_ui_rect){row.x+70,row.y,row.width-70,24},fields[i],sizeof(f->scale_u),&changed);
    }
    if (!sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) || row.width < 180) return;
    const float half = (row.width-6)*0.5f;
    const bool face = sandbox3d_model_button(state,"uv_numeric_face",
        (henka_ui_rect){row.x,row.y,half,24},"Face Preview");
    const bool island = sandbox3d_model_button(state,"uv_numeric_island",
        (henka_ui_rect){row.x+half+6,row.y,half,24},"Island Preview");
    if (!face && !island) return;
    sandbox3d_uv_transform_values v;
    if (!sandbox3d_uv_transform_parse(f,&v))
    {
        sandbox3d_set_status(state,true,"Enter finite values, nonzero scales and a change to preview.");
        return;
    }
    sandbox3d_uv_preview_transform(state,v.pivot,island,v.scale,v.radians,v.offset);
}

static void sandbox3d_draw_uv_face_offsets(sandbox3d_state* state,henka_ui_rect viewport)
{
    if (state->modeling_operator.active ||
        sandbox3d_authoring_object_has_preview(state->authoring_object) ||
        sandbox3d_authoring_object_get_selected_component_count(state->authoring_object)!=1U ||
        !henka_authoring_mesh_get_face(sandbox3d_authoring_object_get_mesh(state->authoring_object),
            sandbox3d_authoring_object_get_selected_face(state->authoring_object))) return;
    sandbox3d_draw_uv_numeric(state,viewport);
    if (state->native_uv_numeric_expanded) return;
    sandbox3d_draw_uv_offset_fields(state,viewport);
    henka_ui_rect row;
    if (!sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) || row.width<180.0f) return;
    const float half=(row.width-6.0f)*0.5f;
    const bool face=sandbox3d_model_button(state,"uv_offset_face",
        (henka_ui_rect){row.x,row.y,half,24.0f},"Move Face");
    const bool island=sandbox3d_model_button(state,"uv_offset_island",
        (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Move Island");
    if (!face && !island) return;
    henka_vec2 offset;
    if (!sandbox3d_uv_read_offset(state,&offset))
    {
        sandbox3d_set_status(state,true,"Enter finite U and V offsets. At least one must be nonzero.");
        return;
    }
    sandbox3d_uv_atlas_preview_affine(state,island,(henka_vec2){1,1},0,offset);
}

static void sandbox3d_uv_preview_component(sandbox3d_state* state,henka_vec2 offset)
{
    henka_result r=sandbox3d_modeling_operator_begin(&state->modeling_operator,
        state->authoring_object,SANDBOX3D_MODELING_OPERATOR_UV_COMPONENT_MOVE);
    if (r==HENKA_SUCCESS)
        r=sandbox3d_modeling_operator_set_uv_component(&state->modeling_operator,
            state->native_uv_component_corner,state->native_uv_component_mode==2U,
            state->native_uv_component_split,offset);
    if (r==HENKA_SUCCESS) r=sandbox3d_modeling_operator_preview(&state->modeling_operator,0,false,false);
    if (r!=HENKA_SUCCESS && state->modeling_operator.active)
        (void)sandbox3d_modeling_operator_cancel(&state->modeling_operator);
    sandbox3d_set_statusf(state,r!=HENKA_SUCCESS,false,
        "UV component move: %s. Apply or Cancel in the atlas.",henka_result_to_string(r));
}

static void sandbox3d_draw_native_uv_component_controls(sandbox3d_state* state,henka_ui_rect viewport)
{
    if (!state->native_uv_component_mode) return;
    henka_ui_rect row;
    const bool busy=state->modeling_operator.active ||
        sandbox3d_authoring_object_has_preview(state->authoring_object);
    const henka_authoring_mesh* mesh=sandbox3d_authoring_object_get_mesh(state->authoring_object);
    const henka_authoring_face* face=state->native_uv_component_selected?
        henka_authoring_mesh_get_face(mesh,state->native_uv_component_face):NULL;
    const bool picked=face && state->native_uv_component_corner<face->corner_count;
    if (sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
    {
        char label[96];
        if (picked)
            (void)snprintf(label,sizeof(label),"Face %u, %s %zu",
                (unsigned)face->id,state->native_uv_component_mode==2U?"edge":"corner",
                state->native_uv_component_corner+1U);
        else (void)snprintf(label,sizeof(label),"Click a UV %s in the atlas.",
            state->native_uv_component_mode==2U?"edge":"corner");
        (void)henka_ui_label(state->ui,row.x,row.y+5.0f,0.8f,label);
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"uv_component_split",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_uv_component_split?"Move: Split UV":"Move: Welded UV") && !busy)
        state->native_uv_component_split=!state->native_uv_component_split;
    sandbox3d_draw_uv_offset_fields(state,viewport);
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"uv_component_preview_move",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},"Preview UV Move") && !busy)
    {
        henka_vec2 offset;
        if (!picked || !sandbox3d_uv_read_offset(state,&offset))
        {
            sandbox3d_set_status(state,true,"Select a UV component and enter a nonzero finite offset.");
            return;
        }
        sandbox3d_uv_preview_component(state,offset);
    }
}

#include "native_uv_paint.inc"

static void sandbox3d_draw_native_uv_atlas(sandbox3d_state* state,henka_ui_rect viewport)
{
    if (!state->authoring_object) return;
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"native_uv_atlas_expand",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_uv_atlas_expanded?"UV Atlas (collapse)":"UV Atlas (expand)"))
        state->native_uv_atlas_expanded=!state->native_uv_atlas_expanded;
    if (!state->native_uv_atlas_expanded) return;
    sandbox3d_draw_native_uv_preview_actions(state,viewport,false);
    sandbox3d_draw_native_uv_harmonic_control(state,viewport);
    sandbox3d_uv_atlas_component_mode(state,viewport);
    sandbox3d_paint_controls(state,viewport);
    if (!state->native_uv_component_mode &&
        sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"uv_drag_scope",(henka_ui_rect){row.x,row.y,row.width,24},
            state->uv_drag_island?"Drag: Island":"Drag: Face") &&
        !state->modeling_operator.active && !sandbox3d_authoring_object_has_preview(state->authoring_object))
        state->uv_drag_island=!state->uv_drag_island;
    const henka_authoring_mesh* mesh=sandbox3d_authoring_object_get_display_mesh(state->authoring_object);
    if (!mesh) return;
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    const bool preview=sandbox3d_authoring_object_has_preview(state->authoring_object);
    const henka_authoring_face_id selected=sandbox3d_authoring_object_get_selected_face(state->authoring_object);
    size_t lines=0;
    for (size_t i=0;i<d.max_faces && lines<=SANDBOX3D_UV_ATLAS_MAX_LINES;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS)
            lines+=henka_authoring_mesh_get_face(mesh,id)->corner_count;
    }
    const bool partial=lines>SANDBOX3D_UV_ATLAS_MAX_LINES;
    if (sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
        (void)henka_ui_label(state->ui,row.x,row.y+4.0f,0.8f,
            state->painting?(partial?"Paint available; selected-face UV guides.":"Drag to paint. TGA exports RGBA."):partial?"Selected face only (atlas draw limit)":preview?"Preview atlas (read only)":
                state->native_uv_component_mode?"Pick or drag a corner or edge":"Pick or drag a face");
    if (sandbox3d_details_flow_next_row(state,viewport,190.0f,1U,&row) && row.width>=150.0f)
    {
        const float size=fminf(row.width-8.0f,180.0f);
        const henka_ui_rect rect={row.x+(row.width-size)*0.5f,row.y+4.0f,size,size};
        (void)henka_ui_overlay_rect(state->ui,rect,(henka_vec4){0.08f,0.10f,0.13f,1});
        for (size_t i=0;i<=4U;++i)
        {
            const float t=(float)i*0.25f;
            const henka_vec4 color=i==0U || i==4U?(henka_vec4){0.42f,0.48f,0.55f,1}:
                (henka_vec4){0.19f,0.22f,0.27f,1};
            (void)henka_ui_overlay_line(state->ui,sandbox3d_uv_atlas_screen(rect,(henka_vec2){t,0}),
                sandbox3d_uv_atlas_screen(rect,(henka_vec2){t,1}),1,color);
            (void)henka_ui_overlay_line(state->ui,sandbox3d_uv_atlas_screen(rect,(henka_vec2){0,t}),
                sandbox3d_uv_atlas_screen(rect,(henka_vec2){1,t}),1,color);
        }
        const henka_vec2 mouse=henka_ui_get_mouse_position(state->ui);
        const bool inside=henka_ui_rect_contains(rect,mouse);
        sandbox3d_observe_rect(state,"atlas_canvas",rect,false);
        henka_ui_interaction_state interaction={0};
        const bool accepts_input=sandbox3d_uv_atlas_accepts_input(preview,
            state->modeling_operator.active,partial,state->painting,state->native_uv_component_mode!=0U);
        (void)henka_ui_custom_interaction(state->ui,"native_uv_atlas_canvas",inside,
            accepts_input,&interaction);
        const henka_vec2 uv={(mouse.x-rect.x)/rect.width,1-(mouse.y-rect.y)/rect.height};
        henka_authoring_face_id hit=HENKA_AUTHORING_INVALID_ID;
        size_t hit_corner=0U;
        double best=49.0;
        size_t drawn=0;
        bool failed=false;
        if (state->painting) failed=!sandbox3d_paint_canvas(state,rect,interaction,mouse,inside && accepts_input);
        for (size_t pass=0;pass<2U && !failed;++pass)
            for (size_t i=0;i<d.max_faces && !failed;++i)
            {
                henka_authoring_face_id id;
                if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS ||
                    (partial && id!=selected) || ((id==selected)!=(pass==1U))) continue;
                const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
                if (interaction.pressed && inside)
                {
                    if (state->native_uv_component_mode)
                        sandbox3d_uv_atlas_pick_component(face,selected,rect,mouse,
                            state->native_uv_component_mode==2U,&hit,&hit_corner,&best);
                    else if (sandbox3d_uv_atlas_hit(face,uv) &&
                        (hit==HENKA_AUTHORING_INVALID_ID || id<hit)) hit=id;
                }
                for (size_t k=0;k<face->corner_count;++k)
                {
                    if (++drawn>SANDBOX3D_UV_ATLAS_MAX_LINES) {failed=true;break;}
                    henka_vec2 a,b;
                    if (!sandbox3d_uv_atlas_clip(face->uvs[k],face->uvs[(k+1U)%face->corner_count],&a,&b))
                        continue;
                    const bool seam=henka_authoring_mesh_edge_is_seam(mesh,face->edges[k]);
                    const henka_vec4 color=id==selected?(henka_vec4){1,0.73f,0.25f,1}:
                        seam?(henka_vec4){0.95f,0.36f,0.36f,1}:(henka_vec4){0.42f,0.75f,0.95f,1};
                    if (henka_ui_overlay_line(state->ui,sandbox3d_uv_atlas_screen(rect,a),
                        sandbox3d_uv_atlas_screen(rect,b),id==selected?2.0f:1.0f,color)!=HENKA_SUCCESS)
                    {failed=true;break;}
                }
            }
        if (state->painting)
        {
            if (failed) (void)henka_ui_label(state->ui,row.x,row.y+size-10,0.8f,"Atlas display budget reached");
            return;
        }
        sandbox3d_uv_drag* drag=&state->uv_drag;
        const sandbox3d_uv_drag current={
            .frame=henka_engine_get_frame_index(state->engine),
            .owner=state->native_uv_component_owner,.revision=state->native_uv_component_revision,
            .mode=state->native_uv_component_mode,.split=state->native_uv_component_split,
            .island=state->uv_drag_island,.selected=selected,.hit=hit,.corner=hit_corner,
            .rect=rect,.start=mouse};
        henka_vec2 delta;
        const sandbox3d_uv_gesture gesture=sandbox3d_uv_drag_step(drag,current,interaction,
            inside && !failed,&delta);
        if (failed)
            (void)henka_ui_label(state->ui,row.x,row.y+size-10.0f,0.8f,"Atlas display budget reached");
        else if (gesture==SANDBOX3D_UV_GUIDE)
        {
            (void)henka_ui_overlay_line(state->ui,drag->start,mouse,2,
                (henka_vec4){0.35f,1,0.55f,1});
        }
        else if (gesture==SANDBOX3D_UV_PICK || gesture==SANDBOX3D_UV_MOVE)
        {
            hit=drag->hit;
            hit_corner=drag->corner;
            const henka_result r=sandbox3d_authoring_object_select_component(state->authoring_object,hit,false);
            if (r==HENKA_SUCCESS)
            {
                state->native_uv_component_face=hit;
                state->native_uv_component_corner=hit_corner;
                state->native_uv_component_selected=state->native_uv_component_mode!=0U;
            }
            else state->native_uv_component_selected=false;
            if (r==HENKA_SUCCESS && gesture==SANDBOX3D_UV_MOVE)
            {
                if (state->native_uv_component_mode) sandbox3d_uv_preview_component(state,delta);
                else sandbox3d_uv_atlas_preview_affine(state,drag->island,(henka_vec2){1,1},0,delta);
            }
            else sandbox3d_set_status(state,r!=HENKA_SUCCESS,r==HENKA_SUCCESS?
                "UV atlas selection updated.":"UV atlas selection rejected.");
        }
        sandbox3d_uv_atlas_mark_component(state,
            sandbox3d_authoring_object_get_display_mesh(state->authoring_object),rect);
    }
    if (state->native_uv_component_mode)
        sandbox3d_draw_native_uv_component_controls(state,viewport);
    else
        sandbox3d_draw_uv_face_offsets(state,viewport);
    sandbox3d_draw_native_uv_preview_actions(state,viewport,true);
    sandbox3d_draw_native_uv_affine_controls(state, viewport);
}

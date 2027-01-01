#include "native_sculpt_panel.inc"

/* A transient ordered stack, scoped to the selected source revision.
 * Preview and bake use the existing scene/render/history transaction. */
static bool sandbox3d_parse_modifier_vector(const char* text,henka_vec3* out)
{
    float values[3];
    const char* cursor=text;
    for (size_t i=0;i<3U;++i)
    {
        char* end=NULL;
        errno=0;
        values[i]=strtof(cursor,&end);
        if (end==cursor || !end || errno==ERANGE || !isfinite(values[i])) return false;
        if (i<2U)
        {
            if (*end!=',') return false;
            cursor=end+1;
        }
        else if (*end!='\0') return false;
    }
    *out=(henka_vec3){values[0],values[1],values[2]};
    return true;
}

/* UI scratch descriptors are never published until both recipe validation and
 * any active preview replacement have succeeded. */
static henka_authoring_modifier_recipe sandbox3d_native_modifier_list(const sandbox3d_state* state)
{
    henka_authoring_modifier_recipe recipe={0};
    recipe.count=state->native_modifier_count;
    for (size_t i=0U;i<recipe.count;++i) recipe.items[i]=state->native_modifiers[i];
    return recipe;
}

static void sandbox3d_native_modifier_copy_list(sandbox3d_state* state,
    const henka_authoring_modifier_recipe* recipe)
{
    state->native_modifier_count=recipe->count;
    for (size_t i=0U;i<recipe->count;++i) state->native_modifiers[i]=recipe->items[i];
}

static void sandbox3d_native_modifier_publish_list(sandbox3d_state* state,
    const henka_authoring_modifier_recipe* recipe,henka_result result)
{
    if (result==HENKA_SUCCESS && !henka_authoring_modifier_recipe_validate(recipe))
        result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS &&
        sandbox3d_authoring_object_has_modifier_preview(state->authoring_object))
        result=sandbox3d_authoring_object_refresh_modifier_preview(state->authoring_object,
            recipe->items,recipe->count,NULL);
    if (result==HENKA_SUCCESS) sandbox3d_native_modifier_copy_list(state,recipe);
    sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
        "Modifier edit: %s. Invalid edits retain the previous list and preview.",
        henka_result_to_string(result));
}

static bool sandbox3d_native_modifier_read_form(const sandbox3d_state* state,
    henka_authoring_modifier* out)
{
    char* end=NULL;
    errno=0;
    const float value=strtof(state->native_modifier_amount,&end);
    bool valid=end!=state->native_modifier_amount && end && *end=='\0' &&
        errno!=ERANGE && isfinite(value);
    henka_authoring_modifier m={0};
    m.enabled=true;
    m.type=state->native_modifier_type;
    m.axis=state->native_modifier_axis;
    m.weld=m.type==HENKA_AUTHORING_MODIFIER_MIRROR && state->native_modifier_weld;
    m.amount=value;
    const henka_vec3 axial=m.axis==HENKA_AUTHORING_MODIFIER_X?(henka_vec3){value,0,0}:
        m.axis==HENKA_AUTHORING_MODIFIER_Y?(henka_vec3){0,value,0}:(henka_vec3){0,0,value};
    if (m.type==HENKA_AUTHORING_MODIFIER_MIRROR) m.origin=axial;
    if (m.type==HENKA_AUTHORING_MODIFIER_ARRAY)
    {
        errno=0;
        const unsigned long long copies=strtoull(state->native_modifier_copies,&end,10);
        valid=valid && state->native_modifier_copies[0]>='0' && state->native_modifier_copies[0]<='9' &&
            end!=state->native_modifier_copies && end && *end=='\0' &&
            errno!=ERANGE && copies>=1UL && copies<=HENKA_AUTHORING_MAX_ARRAY_COPIES &&
            (copies==1UL || value!=0.0f);
        m.copies=(size_t)copies;
        m.offset=axial;
    }
    if (m.type==HENKA_AUTHORING_MODIFIER_SIMPLIFY)
    {
        errno=0;
        const unsigned long long target=strtoull(state->native_simplify_target,&end,10);
        valid=state->native_simplify_target[0]>='0' && state->native_simplify_target[0]<='9' &&
            end!=state->native_simplify_target && end && *end=='\0' && errno!=ERANGE &&
            target>=1UL && target<=HENKA_AUTHORING_MAX_ARRAY_COPIES &&
            sandbox3d_parse_modifier_vector(state->native_simplify_limits,&m.offset) &&
            m.offset.x>=0 && m.offset.y>=0 && m.offset.z>0 && m.offset.z<=1;
        m.copies=(size_t)target;m.amount=0;
    }
    if (henka_authoring_modifier_uses_smoothing(m.type)) valid=valid && value>=0 && value<=1;
    if (m.type==HENKA_AUTHORING_MODIFIER_SOLIDIFY || m.type==HENKA_AUTHORING_MODIFIER_REFINE) valid=valid && value>0;
    if (henka_authoring_modifier_is_boolean(m.type))
    {
        valid=sandbox3d_parse_modifier_vector(state->native_boolean_center,&m.origin) &&
            sandbox3d_parse_modifier_vector(state->native_boolean_extents,&m.offset) &&
            m.offset.x>0 && m.offset.y>0 && m.offset.z>0;
        m.amount=0;
    }
    if (!valid) return false;
    henka_authoring_modifier_recipe check={0};
    if (henka_authoring_modifier_recipe_insert(&check,0U,&m)!=HENKA_SUCCESS) return false;
    *out=m;
    return true;
}

static void sandbox3d_native_simplify_reset_form(sandbox3d_state* state,
    const sandbox3d_authoring_object* object)
{
    const henka_authoring_mesh* mesh=sandbox3d_authoring_object_get_mesh(object);
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    size_t triangles=0U;
    for(size_t i=0U;i<desc.max_faces;++i)
    {
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS)continue;
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
        if(face==NULL||face->corner_count<3U||triangles>SIZE_MAX-(face->corner_count-2U)){triangles=0U;break;}
        triangles+=face->corner_count-2U;
    }
    const int written=snprintf(state->native_simplify_target,sizeof(state->native_simplify_target),"%zu",triangles);
    if(written<0||(size_t)written>=sizeof(state->native_simplify_target))state->native_simplify_target[0]='\0';
    memcpy(state->native_simplify_limits,"0,0,1",sizeof("0,0,1"));
}

static void sandbox3d_draw_native_modifier_stack(sandbox3d_state* state,
    henka_entity entity,henka_ui_rect viewport)
{
    sandbox3d_authoring_object* object=state->authoring_object;
    if (!object) return;
    sandbox3d_draw_native_sculpt(state,entity,viewport);
    const uint64_t revision=sandbox3d_authoring_object_get_geometry_revision(object);
    if (state->native_modifier_owner!=entity || state->native_modifier_revision!=revision)
    {
        state->native_modifier_owner=entity;
        state->native_modifier_revision=revision;
        state->native_modifier_count=0;
        state->native_modifier_type=HENKA_AUTHORING_MODIFIER_MIRROR;
        state->native_modifier_axis=HENKA_AUTHORING_MODIFIER_X;
        state->native_modifier_weld=false;
        (void)snprintf(state->native_modifier_amount,sizeof(state->native_modifier_amount),"0");
        (void)snprintf(state->native_modifier_copies,sizeof(state->native_modifier_copies),"3");
        sandbox3d_native_simplify_reset_form(state,object);
        (void)snprintf(state->native_boolean_center,sizeof(state->native_boolean_center),"0,0,0");
        (void)snprintf(state->native_boolean_extents,sizeof(state->native_boolean_extents),"0.25,0.25,1");
    }
    if (sandbox3d_authoring_object_has_region_preview(object))
    {
        henka_ui_rect controls;
        if (sandbox3d_details_flow_next_row(state,viewport,28,1,&controls))
        {
            const float w=(controls.width-4)/2;
            const bool apply=sandbox3d_model_button(state,"native_region_apply",
                (henka_ui_rect){controls.x,controls.y,w,24},"Apply Region");
            const bool cancel=sandbox3d_model_button(state,"native_region_cancel",
                (henka_ui_rect){controls.x+w+4,controls.y,w,24},"Cancel");
            if (apply || cancel)
            {
                const henka_result r=apply ? sandbox3d_authoring_object_commit_preview(object)
                    : sandbox3d_authoring_object_cancel_preview(object);
                if (apply && r==HENKA_SUCCESS) sandbox3d_mark_generic_modeling_applied(state,entity);
                sandbox3d_set_statusf(state,r!=HENKA_SUCCESS,false,"Region %s: %s",
                    apply?"apply":"cancel",henka_result_to_string(r));
            }
        }
        return;
    }
    const bool preview=sandbox3d_authoring_object_has_modifier_preview(object);
    const bool busy=state->modeling_operator.active ||
        (sandbox3d_authoring_object_has_preview(object) && !preview);
    const bool editable=!busy;
    if (preview)
    {
        henka_authoring_modifier_recipe visible;
        if (sandbox3d_authoring_object_get_preview_modifier_recipe(object,&visible)==HENKA_SUCCESS)
            sandbox3d_native_modifier_copy_list(state,&visible);
        else return;
    }
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"native_modifier_expand",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_modifier_expanded || preview?"Modifiers (collapse)":"Modifiers (expand)") &&
        !preview)
        state->native_modifier_expanded=!state->native_modifier_expanded;
    if (!state->native_modifier_expanded && !preview) return;
    const char* types[HENKA_AUTHORING_MODIFIER_COUNT]={"Mirror","Array","Shear","Taper","Twist","Bend","Triangulate","Subdivision","Solidify","Box Union","Box Difference","Box Intersection","Loop","Relax","Refine","Retriangulate","Recover Quads","Curved Retopo","Simplify"};
    const char* axes[]={"X","Y","Z"};
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"native_simplify_choose",(henka_ui_rect){row.x,row.y,row.width,24.0f},"Choose Simplify") && editable)
    {
        state->native_modifier_type=HENKA_AUTHORING_MODIFIER_SIMPLIFY;
        memcpy(state->native_modifier_amount,"0",sizeof("0"));
        sandbox3d_native_simplify_reset_form(state,object);
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const float half=(row.width-6.0f)*0.5f;
        if (sandbox3d_model_button(state,"native_modifier_type",
            (henka_ui_rect){row.x,row.y,half,24.0f},types[state->native_modifier_type]) && editable)
        {
            state->native_modifier_type=(henka_authoring_modifier_type)
                (((unsigned)state->native_modifier_type+1U)%(unsigned)HENKA_AUTHORING_MODIFIER_COUNT);
            (void)snprintf(state->native_modifier_amount,sizeof(state->native_modifier_amount),
                "%s",state->native_modifier_type==HENKA_AUTHORING_MODIFIER_MIRROR?"0":
                    state->native_modifier_type==HENKA_AUTHORING_MODIFIER_ARRAY?"2":
                    state->native_modifier_type==HENKA_AUTHORING_MODIFIER_RELAX?"0.5":
                    state->native_modifier_type==HENKA_AUTHORING_MODIFIER_RETRIANGULATE?"0":
                    state->native_modifier_type==HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY?"0.01":
                    state->native_modifier_type==HENKA_AUTHORING_MODIFIER_RECOVER_QUADS?"1.1":
                    state->native_modifier_type==HENKA_AUTHORING_MODIFIER_SIMPLIFY?"0":
                    henka_authoring_modifier_uses_smoothing(state->native_modifier_type)?"1":"0.25");
        }
        char axis[24];
        (void)snprintf(axis,sizeof(axis),"Axis %s",axes[state->native_modifier_axis]);
        if (state->native_modifier_type!=HENKA_AUTHORING_MODIFIER_SIMPLIFY &&
            sandbox3d_model_button(state,"native_modifier_axis",
            (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},axis) && editable)
            state->native_modifier_axis=(henka_authoring_modifier_axis)
                (((unsigned)state->native_modifier_axis+1U)%3U);
    }
    if (state->native_modifier_type!=HENKA_AUTHORING_MODIFIER_SIMPLIFY &&
        !henka_authoring_modifier_is_boolean(state->native_modifier_type) &&
        sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const char* label=state->native_modifier_type==HENKA_AUTHORING_MODIFIER_MIRROR?"Plane":
            state->native_modifier_type==HENKA_AUTHORING_MODIFIER_ARRAY?"Spacing":
            state->native_modifier_type==HENKA_AUTHORING_MODIFIER_REFINE?"Length":
            state->native_modifier_type==HENKA_AUTHORING_MODIFIER_RETRIANGULATE?"Min gain":
            state->native_modifier_type==HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY?"Max error":
            state->native_modifier_type==HENKA_AUTHORING_MODIFIER_RECOVER_QUADS?"Diagonal":
            state->native_modifier_type==HENKA_AUTHORING_MODIFIER_SOLIDIFY?"Thickness":
            henka_authoring_modifier_uses_smoothing(state->native_modifier_type)?"Smooth":
            "Factor";
        (void)henka_ui_label(state->ui,row.x,row.y+6.0f,0.8f,label);
        bool changed=false;
        (void)henka_ui_text_field(state->ui,"native_modifier_amount",
            (henka_ui_rect){row.x+70.0f,row.y,row.width-70.0f,24.0f},
            state->native_modifier_amount,sizeof(state->native_modifier_amount),&changed);
    }
    if (state->native_modifier_type==HENKA_AUTHORING_MODIFIER_SIMPLIFY)
    {
        if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
        {
            bool changed=false;
            (void)henka_ui_label(state->ui,row.x,row.y+6.0f,0.8f,"Triangles");
            (void)henka_ui_text_field(state->ui,"native_simplify_target",
                (henka_ui_rect){row.x+80.0f,row.y,row.width-80.0f,24.0f},state->native_simplify_target,sizeof(state->native_simplify_target),&changed);
        }
        if (sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
            (void)henka_ui_label(state->ui,row.x,row.y+5.0f,0.8f,"Max local error, UV error, min normal dot");
        if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row))
        {
            bool changed=false;
            (void)henka_ui_text_field(state->ui,"native_simplify_limits",
                (henka_ui_rect){row.x,row.y,row.width,24.0f},state->native_simplify_limits,sizeof(state->native_simplify_limits),&changed);
        }
        if (sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
            (void)henka_ui_label(state->ui,row.x,row.y+5.0f,0.8f,"Triangle mesh only. Unreachable targets are rejected.");
    }
    if (henka_authoring_modifier_is_boolean(state->native_modifier_type))
    {
        const char* labels[]={"Center XYZ","Half XYZ"};
        const char* ids[]={"native_boolean_center","native_boolean_extents"};
        char* values[]={state->native_boolean_center,state->native_boolean_extents};
        for (size_t i=0;i<2U;++i)
        {
            if (!sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) || row.width<180.0f) continue;
            bool changed=false;
            (void)henka_ui_label(state->ui,row.x,row.y+6.0f,0.8f,labels[i]);
            (void)henka_ui_text_field(state->ui,ids[i],
                (henka_ui_rect){row.x+85.0f,row.y,row.width-85.0f,24.0f},
                values[i],sizeof(state->native_boolean_center),&changed);
        }
    }
    if (state->native_modifier_type==HENKA_AUTHORING_MODIFIER_ARRAY &&
        sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        bool changed=false;
        (void)henka_ui_label(state->ui,row.x,row.y+6.0f,0.8f,"Copies");
        (void)henka_ui_text_field(state->ui,"native_modifier_copies",
            (henka_ui_rect){row.x+70.0f,row.y,row.width-70.0f,24.0f},
            state->native_modifier_copies,sizeof(state->native_modifier_copies),&changed);
    }
    if (state->native_modifier_type==HENKA_AUTHORING_MODIFIER_MIRROR &&
        sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"native_modifier_weld",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_modifier_weld?"Weld exact plane: On":"Weld exact plane: Off") && editable)
        state->native_modifier_weld=!state->native_modifier_weld;
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const float half=(row.width-6.0f)*0.5f;
        if (sandbox3d_model_button(state,"native_modifier_add",
            (henka_ui_rect){row.x,row.y,half,24.0f},"Add") && editable)
        {
            henka_authoring_modifier m;
            henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
            const henka_result r=sandbox3d_native_modifier_read_form(state,&m)?
                henka_authoring_modifier_recipe_insert(&recipe,recipe.count,&m):
                HENKA_ERROR_INVALID_ARGUMENT;
            sandbox3d_native_modifier_publish_list(state,&recipe,r);
        }
        if (sandbox3d_model_button(state,"native_modifier_remove",
            (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Remove Last") &&
            editable && state->native_modifier_count)
        {
            henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
            const henka_result r=henka_authoring_modifier_recipe_remove(&recipe,recipe.count-1U);
            sandbox3d_native_modifier_publish_list(state,&recipe,r);
        }
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=200.0f)
    {
        const float half=(row.width-6.0f)*0.5f;
        const bool linear=sandbox3d_model_button(state,"native_refine_linear",
            (henka_ui_rect){row.x,row.y,half,24},"Refine Flat");
        const bool smooth=sandbox3d_model_button(state,"native_refine_smooth",
            (henka_ui_rect){row.x+half+6,row.y,half,24},"Refine Smooth");
        if (editable && (linear || smooth))
        {
            /* Append both operations together. Do not leave half a preset in
             * the visible list if the recipe is full or a live preview fails. */
            henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
            henka_authoring_modifier item={0};
            item.enabled=true;
            item.type=HENKA_AUTHORING_MODIFIER_TRIANGULATE;
            henka_result r=henka_authoring_modifier_recipe_insert(&recipe,recipe.count,&item);
            if (r==HENKA_SUCCESS)
            {
                item.type=HENKA_AUTHORING_MODIFIER_LOOP;
                item.amount=smooth ? 1.0f : 0.0f;
                r=henka_authoring_modifier_recipe_insert(&recipe,recipe.count,&item);
            }
            sandbox3d_native_modifier_publish_list(state,&recipe,r);
        }
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) &&
        sandbox3d_model_button(state,"native_retopology",
            (henka_ui_rect){row.x,row.y,row.width,24},"Improve Triangles + Recover Quads") && editable)
    {
        henka_authoring_modifier_recipe recipe = sandbox3d_native_modifier_list(state);
        const henka_authoring_modifier stages[] = {
            {.type=HENKA_AUTHORING_MODIFIER_RETRIANGULATE,.enabled=true},
            {.type=HENKA_AUTHORING_MODIFIER_RECOVER_QUADS,.enabled=true,.amount=1.1f}
        };
        henka_result result = HENKA_SUCCESS;
        for (size_t i = 0; i < sizeof(stages)/sizeof(stages[0]) && result == HENKA_SUCCESS; ++i)
            result = henka_authoring_modifier_recipe_insert(&recipe, recipe.count, &stages[i]);
        sandbox3d_native_modifier_publish_list(state, &recipe, result);
    }
    if (editable && !preview && !state->native_modifier_count &&
        (state->native_modifier_type==HENKA_AUTHORING_MODIFIER_RECOVER_QUADS ||
         state->native_modifier_type==HENKA_AUTHORING_MODIFIER_RETRIANGULATE ||
         state->native_modifier_type==HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY) &&
        sandbox3d_authoring_object_get_selection_mode(object)==SANDBOX3D_AUTHORING_SELECTION_FACE &&
        sandbox3d_details_flow_next_row(state,viewport,28,1,&row) &&
        sandbox3d_model_button(state,"native_region_preview",row,"Preview on Selected Faces"))
    {
        henka_authoring_modifier op={0};
        size_t flips=0;
        const henka_result r=sandbox3d_native_modifier_read_form(state,&op)
            ? sandbox3d_authoring_object_preview_retopology_region(object,&op,&flips)
            : HENKA_ERROR_INVALID_ARGUMENT;
        if (r!=HENKA_SUCCESS)
            sandbox3d_set_statusf(state,true,false,"Select adjoining triangles and check the amount. %s",
                henka_result_to_string(r));
        else if (op.type==HENKA_AUTHORING_MODIFIER_RECOVER_QUADS)
            sandbox3d_set_statusf(state,false,false,"Quads recovered in selection: %zu.",flips);
        else sandbox3d_set_statusf(state,false,false,"Selected region: %zu improving flips.",flips);
        return;
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const float half=(row.width-6.0f)*0.5f;
        if (sandbox3d_model_button(state,"native_modifier_store_recipe",
            (henka_ui_rect){row.x,row.y,half,24.0f},"Store Recipe") && editable && !preview)
        {
            henka_authoring_modifier_recipe recipe={0};
            recipe.count=state->native_modifier_count;
            for (size_t i=0;i<recipe.count;++i) recipe.items[i]=state->native_modifiers[i];
            const henka_result r=sandbox3d_authoring_object_set_modifier_recipe(object,&recipe);
            sandbox3d_set_status(state,r!=HENKA_SUCCESS,r==HENKA_SUCCESS?
                "Recipe stored on object. Save Asset to persist it.":"Recipe rejected.");
        }
        if (sandbox3d_model_button(state,"native_modifier_load_recipe",
            (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Load Recipe") && editable)
        {
            henka_authoring_modifier_recipe recipe;
            const henka_result r=sandbox3d_authoring_object_get_modifier_recipe(object,&recipe);
            if (r==HENKA_SUCCESS)
            {
                sandbox3d_native_modifier_publish_list(state,&recipe,r);
            }
            else sandbox3d_set_status(state,true,"Recipe unavailable.");
        }
    }
    if (preview && sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
        (void)henka_ui_label(state->ui,row.x,row.y+5.0f,0.8f,
            "Live preview: edits are evaluated from the source.");
    bool pending_edit=false;
    henka_authoring_modifier_recipe pending_recipe={0};
    henka_result pending_result=HENKA_SUCCESS;
    for (size_t i=0U;i<state->native_modifier_count;++i)
    {
        const henka_authoring_modifier m=state->native_modifiers[i];
        if (sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
        {
            char label[128];
            if (m.type==HENKA_AUTHORING_MODIFIER_ARRAY)
                (void)snprintf(label,sizeof(label),"%zu. Array (%zu) %s",i+1U,m.copies,
                    m.enabled?"On":"Off");
            else if (m.type==HENKA_AUTHORING_MODIFIER_SIMPLIFY)
                (void)snprintf(label,sizeof(label),"%zu. Simplify (%zu; %.2g,%.2g,%.2g) %s",i+1U,m.copies,
                    (double)m.offset.x,(double)m.offset.y,(double)m.offset.z,m.enabled?"On":"Off");
            else if (henka_authoring_modifier_is_boolean(m.type))
                (void)snprintf(label,sizeof(label),"%zu. %s (%.2g,%.2g,%.2g) %s",i+1U,
                    types[m.type],(double)m.offset.x,(double)m.offset.y,(double)m.offset.z,
                    m.enabled?"On":"Off");
            else
                (void)snprintf(label,sizeof(label),"%zu. %s %s %.3g %s",i+1U,types[m.type],
                    axes[m.axis],(double)m.amount,m.enabled?"On":"Off");
            (void)henka_ui_label(state->ui,row.x,row.y+5.0f,0.8f,label);
        }
        if (!editable) continue;
        if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
        {
            char id[48];
            const float third=(row.width-12.0f)/3.0f;
            (void)snprintf(id,sizeof(id),"native_modifier_up_%zu",i);
            if (sandbox3d_model_button(state,id,(henka_ui_rect){row.x,row.y,third,24.0f},"Up") && !pending_edit && i>0U)
            {
                pending_recipe=sandbox3d_native_modifier_list(state);
                pending_result=henka_authoring_modifier_recipe_move(&pending_recipe,i,i-1U);
                pending_edit=true;
            }
            (void)snprintf(id,sizeof(id),"native_modifier_down_%zu",i);
            if (sandbox3d_model_button(state,id,(henka_ui_rect){row.x+third+6.0f,row.y,third,24.0f},"Down") && !pending_edit &&
                i+1U<state->native_modifier_count)
            {
                pending_recipe=sandbox3d_native_modifier_list(state);
                pending_result=henka_authoring_modifier_recipe_move(&pending_recipe,i,i+1U);
                pending_edit=true;
            }
            (void)snprintf(id,sizeof(id),"native_modifier_delete_%zu",i);
            if (sandbox3d_model_button(state,id,(henka_ui_rect){row.x+2.0f*(third+6.0f),row.y,third,24.0f},"Remove") && !pending_edit)
            {
                pending_recipe=sandbox3d_native_modifier_list(state);
                pending_result=henka_authoring_modifier_recipe_remove(&pending_recipe,i);
                pending_edit=true;
            }
        }
        if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
        {
            char id[48];
            const float half=(row.width-6.0f)*0.5f;
            (void)snprintf(id,sizeof(id),"native_modifier_toggle_%zu",i);
            if (sandbox3d_model_button(state,id,(henka_ui_rect){row.x,row.y,half,24.0f},
                m.enabled?"Disable":"Enable") && !pending_edit)
            {
                henka_authoring_modifier item=m;
                item.enabled=!m.enabled;
                pending_recipe=sandbox3d_native_modifier_list(state);
                pending_result=henka_authoring_modifier_recipe_replace(&pending_recipe,i,&item);
                pending_edit=true;
            }
            (void)snprintf(id,sizeof(id),"native_modifier_replace_%zu",i);
            if (sandbox3d_model_button(state,id,
                (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Use Form") && !pending_edit)
            {
                henka_authoring_modifier item;
                pending_recipe=sandbox3d_native_modifier_list(state);
                pending_result=HENKA_ERROR_INVALID_ARGUMENT;
                if (sandbox3d_native_modifier_read_form(state,&item))
                {
                    item.enabled=m.enabled;
                    pending_result=henka_authoring_modifier_recipe_replace(&pending_recipe,i,&item);
                }
                pending_edit=true;
            }
        }
    }
    if (pending_edit)
        sandbox3d_native_modifier_publish_list(state,&pending_recipe,pending_result);
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const float half=(row.width-6.0f)*0.5f;
        if (preview)
        {
            bool any_enabled=false;
            for (size_t i=0U;i<state->native_modifier_count;++i)
                any_enabled=any_enabled || state->native_modifiers[i].enabled;
            if (sandbox3d_model_button(state,"native_modifier_apply",
                (henka_ui_rect){row.x,row.y,half,24.0f},"Apply Stack") && any_enabled)
            {
                const henka_result result=sandbox3d_authoring_object_commit_preview(object);
                if (result==HENKA_SUCCESS)
                {
                    state->native_modifier_count=0;
                    sandbox3d_mark_generic_modeling_applied(state,entity);
                }
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Modifier apply: %s",henka_result_to_string(result));
            }
            if (sandbox3d_model_button(state,"native_modifier_cancel",
                (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Cancel"))
            {
                const henka_result result=sandbox3d_authoring_object_cancel_preview(object);
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Modifier cancel: %s",henka_result_to_string(result));
            }
        }
        else
        {
            if (sandbox3d_model_button(state,"native_modifier_preview",
                (henka_ui_rect){row.x,row.y,half,24.0f},"Preview Stack") && editable &&
                state->native_modifier_count)
            {
                const henka_result result=sandbox3d_authoring_object_preview_modifiers(object,
                    state->native_modifiers,state->native_modifier_count,NULL);
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Modifier preview: %s. For warped or concave faces, triangulate first.",henka_result_to_string(result));
            }
            if (sandbox3d_model_button(state,"native_modifier_clear",
                (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Clear") && editable)
            {
                const henka_authoring_modifier_recipe recipe={0};
                sandbox3d_native_modifier_publish_list(state,&recipe,HENKA_SUCCESS);
            }
        }
    }
}

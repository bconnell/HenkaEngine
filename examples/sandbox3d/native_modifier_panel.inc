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
        const unsigned long copies=strtoul(state->native_modifier_copies,&end,10);
        valid=valid && end!=state->native_modifier_copies && end && *end=='\0' &&
            errno!=ERANGE && copies>=1UL && copies<=HENKA_AUTHORING_MAX_ARRAY_COPIES &&
            (copies==1UL || value!=0.0f);
        m.copies=(size_t)copies;
        m.offset=axial;
    }
    if (m.type==HENKA_AUTHORING_MODIFIER_SUBDIVISION) valid=valid && value>=0 && value<=1;
    if (m.type==HENKA_AUTHORING_MODIFIER_SOLIDIFY) valid=valid && value>0;
    if (m.type>=HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION)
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
        (void)snprintf(state->native_boolean_center,sizeof(state->native_boolean_center),"0,0,0");
        (void)snprintf(state->native_boolean_extents,sizeof(state->native_boolean_extents),"0.25,0.25,1");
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
        henka_ui_button(state->ui,"native_modifier_expand",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_modifier_expanded || preview?"Modifiers (collapse)":"Modifiers (expand)") &&
        !preview)
        state->native_modifier_expanded=!state->native_modifier_expanded;
    if (!state->native_modifier_expanded && !preview) return;
    const char* types[]={"Mirror","Array","Shear","Taper","Twist","Bend","Triangulate","Subdivision","Solidify","Box Union","Box Difference","Box Intersection"};
    const char* axes[]={"X","Y","Z"};
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const float half=(row.width-6.0f)*0.5f;
        if (henka_ui_button(state->ui,"native_modifier_type",
            (henka_ui_rect){row.x,row.y,half,24.0f},types[state->native_modifier_type]) && editable)
        {
            state->native_modifier_type=(henka_authoring_modifier_type)
                (((unsigned)state->native_modifier_type+1U)%(unsigned)HENKA_AUTHORING_MODIFIER_COUNT);
            (void)snprintf(state->native_modifier_amount,sizeof(state->native_modifier_amount),
                "%s",state->native_modifier_type==HENKA_AUTHORING_MODIFIER_MIRROR?"0":
                    state->native_modifier_type==HENKA_AUTHORING_MODIFIER_ARRAY?"2":
                    state->native_modifier_type==HENKA_AUTHORING_MODIFIER_SUBDIVISION?"1":"0.25");
        }
        char axis[24];
        (void)snprintf(axis,sizeof(axis),"Axis %s",axes[state->native_modifier_axis]);
        if (henka_ui_button(state->ui,"native_modifier_axis",
            (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},axis) && editable)
            state->native_modifier_axis=(henka_authoring_modifier_axis)
                (((unsigned)state->native_modifier_axis+1U)%3U);
    }
    if (state->native_modifier_type<HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION &&
        sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const char* label=state->native_modifier_type==HENKA_AUTHORING_MODIFIER_MIRROR?"Plane":
            state->native_modifier_type==HENKA_AUTHORING_MODIFIER_ARRAY?"Spacing":
            state->native_modifier_type==HENKA_AUTHORING_MODIFIER_SOLIDIFY?"Thickness":
            state->native_modifier_type==HENKA_AUTHORING_MODIFIER_SUBDIVISION?"Smooth":
            state->native_modifier_type>=HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION?"Half size":"Factor";
        (void)henka_ui_label(state->ui,row.x,row.y+6.0f,0.8f,label);
        bool changed=false;
        (void)henka_ui_text_field(state->ui,"native_modifier_amount",
            (henka_ui_rect){row.x+70.0f,row.y,row.width-70.0f,24.0f},
            state->native_modifier_amount,sizeof(state->native_modifier_amount),&changed);
    }
    if (state->native_modifier_type>=HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION)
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
        henka_ui_button(state->ui,"native_modifier_weld",
            (henka_ui_rect){row.x,row.y,row.width,24.0f},
            state->native_modifier_weld?"Weld exact plane: On":"Weld exact plane: Off") && editable)
        state->native_modifier_weld=!state->native_modifier_weld;
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const float half=(row.width-6.0f)*0.5f;
        if (henka_ui_button(state->ui,"native_modifier_add",
            (henka_ui_rect){row.x,row.y,half,24.0f},"Add") && editable)
        {
            henka_authoring_modifier m;
            henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
            const henka_result r=sandbox3d_native_modifier_read_form(state,&m)?
                henka_authoring_modifier_recipe_insert(&recipe,recipe.count,&m):
                HENKA_ERROR_INVALID_ARGUMENT;
            sandbox3d_native_modifier_publish_list(state,&recipe,r);
        }
        if (henka_ui_button(state->ui,"native_modifier_remove",
            (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Remove Last") &&
            editable && state->native_modifier_count)
        {
            henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
            const henka_result r=henka_authoring_modifier_recipe_remove(&recipe,recipe.count-1U);
            sandbox3d_native_modifier_publish_list(state,&recipe,r);
        }
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const float half=(row.width-6.0f)*0.5f;
        if (henka_ui_button(state->ui,"native_modifier_store_recipe",
            (henka_ui_rect){row.x,row.y,half,24.0f},"Store Recipe") && editable && !preview)
        {
            henka_authoring_modifier_recipe recipe={0};
            recipe.count=state->native_modifier_count;
            for (size_t i=0;i<recipe.count;++i) recipe.items[i]=state->native_modifiers[i];
            const henka_result r=sandbox3d_authoring_object_set_modifier_recipe(object,&recipe);
            sandbox3d_set_status(state,r!=HENKA_SUCCESS,r==HENKA_SUCCESS?
                "Recipe stored on object. Save Asset to persist it.":"Recipe rejected.");
        }
        if (henka_ui_button(state->ui,"native_modifier_load_recipe",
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
    for (size_t i=0U;i<state->native_modifier_count;++i)
    {
        const henka_authoring_modifier m=state->native_modifiers[i];
        if (sandbox3d_details_flow_next_row(state,viewport,24.0f,1U,&row))
        {
            char label[128];
            if (m.type==HENKA_AUTHORING_MODIFIER_ARRAY)
                (void)snprintf(label,sizeof(label),"%zu. Array (%zu) %s",i+1U,m.copies,
                    m.enabled?"On":"Off");
            else if (m.type>=HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION)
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
            if (henka_ui_button(state->ui,id,(henka_ui_rect){row.x,row.y,third,24.0f},"Up") && i>0U)
            {
                henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
                const henka_result r=henka_authoring_modifier_recipe_move(&recipe,i,i-1U);
                sandbox3d_native_modifier_publish_list(state,&recipe,r);
                return;
            }
            (void)snprintf(id,sizeof(id),"native_modifier_down_%zu",i);
            if (henka_ui_button(state->ui,id,(henka_ui_rect){row.x+third+6.0f,row.y,third,24.0f},"Down") &&
                i+1U<state->native_modifier_count)
            {
                henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
                const henka_result r=henka_authoring_modifier_recipe_move(&recipe,i,i+1U);
                sandbox3d_native_modifier_publish_list(state,&recipe,r);
                return;
            }
            (void)snprintf(id,sizeof(id),"native_modifier_delete_%zu",i);
            if (henka_ui_button(state->ui,id,(henka_ui_rect){row.x+2.0f*(third+6.0f),row.y,third,24.0f},"Remove"))
            {
                henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
                const henka_result r=henka_authoring_modifier_recipe_remove(&recipe,i);
                sandbox3d_native_modifier_publish_list(state,&recipe,r);
                return;
            }
        }
        if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
        {
            char id[48];
            const float half=(row.width-6.0f)*0.5f;
            (void)snprintf(id,sizeof(id),"native_modifier_toggle_%zu",i);
            if (henka_ui_button(state->ui,id,(henka_ui_rect){row.x,row.y,half,24.0f},
                m.enabled?"Disable":"Enable"))
            {
                henka_authoring_modifier item=m;
                item.enabled=!m.enabled;
                henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
                const henka_result r=henka_authoring_modifier_recipe_replace(&recipe,i,&item);
                sandbox3d_native_modifier_publish_list(state,&recipe,r);
                return;
            }
            (void)snprintf(id,sizeof(id),"native_modifier_replace_%zu",i);
            if (henka_ui_button(state->ui,id,
                (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Use Form"))
            {
                henka_authoring_modifier item;
                henka_authoring_modifier_recipe recipe=sandbox3d_native_modifier_list(state);
                henka_result r=HENKA_ERROR_INVALID_ARGUMENT;
                if (sandbox3d_native_modifier_read_form(state,&item))
                {
                    item.enabled=m.enabled;
                    r=henka_authoring_modifier_recipe_replace(&recipe,i,&item);
                }
                sandbox3d_native_modifier_publish_list(state,&recipe,r);
                return;
            }
        }
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28.0f,1U,&row) && row.width>=180.0f)
    {
        const float half=(row.width-6.0f)*0.5f;
        if (preview)
        {
            bool any_enabled=false;
            for (size_t i=0U;i<state->native_modifier_count;++i)
                any_enabled=any_enabled || state->native_modifiers[i].enabled;
            if (henka_ui_button(state->ui,"native_modifier_apply",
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
            if (henka_ui_button(state->ui,"native_modifier_cancel",
                (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Cancel"))
            {
                const henka_result result=sandbox3d_authoring_object_cancel_preview(object);
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Modifier cancel: %s",henka_result_to_string(result));
            }
        }
        else
        {
            if (henka_ui_button(state->ui,"native_modifier_preview",
                (henka_ui_rect){row.x,row.y,half,24.0f},"Preview Stack") && editable &&
                state->native_modifier_count)
            {
                const henka_result result=sandbox3d_authoring_object_preview_modifiers(object,
                    state->native_modifiers,state->native_modifier_count,NULL);
                sandbox3d_set_statusf(state,result!=HENKA_SUCCESS,false,
                    "Modifier preview: %s. Nonlinear tools require triangles.",henka_result_to_string(result));
            }
            if (henka_ui_button(state->ui,"native_modifier_clear",
                (henka_ui_rect){row.x+half+6.0f,row.y,half,24.0f},"Clear") && editable)
            {
                const henka_authoring_modifier_recipe recipe={0};
                sandbox3d_native_modifier_publish_list(state,&recipe,HENKA_SUCCESS);
            }
        }
    }
}

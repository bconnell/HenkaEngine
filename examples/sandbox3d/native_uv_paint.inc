static henka_vec4 sandbox3d_ink_color(unsigned ink)
{
    const uint32_t c=sandbox3d_ink(ink);
    return (henka_vec4){(float)(c>>16)/255.0f,(float)((c>>8)&255U)/255.0f,(float)(c&255U)/255.0f,1};
}

static void sandbox3d_layer_action(sandbox3d_state* state, sandbox3d_paint* paint,
    sandbox3d_paint_action action)
{
    state->paint_drag.captured = false;
    const henka_result result = sandbox3d_layer_change(paint,action);
    if (result != HENKA_SUCCESS)
        sandbox3d_set_statusf(state,true,false,"Layer unchanged: %s",henka_result_to_string(result));
}

static void sandbox3d_paint_controls(sandbox3d_state* state,henka_ui_rect viewport)
{
    henka_ui_rect row;
    sandbox3d_paint* paint=sandbox3d_authoring_paint(state->authoring_object);
    if (sandbox3d_details_flow_next_row(state, viewport, 28, 1, &row))
    {
        const float width = (row.width - 4) * 0.5f;
        if (sandbox3d_model_button(state, "uv_paint_mode",
            (henka_ui_rect){row.x,row.y,width,24}, state->painting ? "Paint: On" : "Paint: Off"))
        {
            state->painting = !state->painting;
            state->paint_drag.captured = state->uv_drag.captured = false;
            if (!state->ink) state->ink = 2;
        }
        if (state->painting && sandbox3d_model_button(state, "uv_fill",
            (henka_ui_rect){row.x+width+4,row.y,width,24}, paint->fill_mode ? "Tool: Fill" : "Tool: Brush"))
        {
            state->paint_drag.captured = false;
            paint->fill_mode = !paint->fill_mode;
        }
    }
    if (state->painting && sandbox3d_details_flow_next_row(state,viewport,28,1,&row) &&
        sandbox3d_model_button(state,"uv_project",row,"Project Next Stroke on Object"))
    {
        if (state->sculpt_capture.armed || sandbox3d_authoring_object_has_preview(state->authoring_object) ||
            !sandbox3d_try_arm_surface_tool(state))
        {
            sandbox3d_set_status(state,true,"Finish the active tool before projecting paint.");
            return;
        }
        state->project_ink = true;
        state->project_owner = sandbox3d_authoring_object_get_entity(state->authoring_object);
        state->project_revision = sandbox3d_authoring_object_get_geometry_revision(state->authoring_object);
        sandbox3d_set_status(state,false,"Drag on the selected surface. Release to paint. Escape cancels.");
    }
    if (!state->painting) return;
    if (sandbox3d_details_flow_next_row(state,viewport,28,1,&row))
    {
        const float w=(row.width-4)/2;
        if (sandbox3d_model_button(state,"uv_palette",(henka_ui_rect){row.x,row.y,w,24},
            state->paint_palette_open ? "Close Palette" : "Palette"))
        {
            state->paint_drag.captured=false;
            state->paint_palette_open=!state->paint_palette_open;
        }
        if (!sandbox3d_layer_hidden(paint,paint->active) &&
            sandbox3d_model_button(state,"uv_layer_clear",(henka_ui_rect){row.x+w+4,row.y,w,24},"Clear Layer"))
        {
            state->paint_drag.captured=false;
            const sandbox3d_tile empty={0};
            const henka_result r=sandbox3d_paint_commit(paint,&empty);
            if (r!=HENKA_SUCCESS)
                sandbox3d_set_statusf(state,true,false,"Layer unchanged: %s",henka_result_to_string(r));
            else sandbox3d_set_status(state,false,"Active layer is empty.");
        }
    }
    if (state->paint_palette_open)
    {
        static const char* const names[]={"Erase","Ink","White","Slate","Red","Orange","Gold","Lime",
            "Green","Aqua","Blue","Indigo","Purple","Pink","Brown","Peach"};
        for (unsigned pair=0;pair<8;++pair)
        {
            if (!sandbox3d_details_flow_next_row(state,viewport,28,1,&row)) continue;
            const float w=(row.width-4)/2;
            for (unsigned side=0;side<2;++side)
            {
                const unsigned index=pair*2+side;
                const float x=row.x+(float)side*(w+4);
                char id[32],label[32];
                (void)snprintf(id,sizeof(id),"uv_color_%u",index);
                (void)snprintf(label,sizeof(label),"%s%s",state->ink==index?"* ":"",names[index]);
                if (sandbox3d_model_button(state,id,(henka_ui_rect){x,row.y,w,24},label))
                {
                    state->paint_drag.captured=false;
                    state->ink=index;
                    sandbox3d_set_statusf(state,false,false,"Paint tool: %s",names[index]);
                }
                if (index && w>=104)
                    (void)henka_ui_overlay_rect(state->ui,(henka_ui_rect){x+w-16,row.y+6,12,12},
                        sandbox3d_ink_color(index));
            }
        }
    }
    if (!paint->fill_mode && sandbox3d_details_flow_next_row(state,viewport,28,1,&row))
    {
        const float w=(row.width-8)/3;
        char label[32];
        (void)snprintf(label,sizeof(label),"Radius %u",paint->radius);
        if (paint->radius && sandbox3d_model_button(state,"uv_smaller",
            (henka_ui_rect){row.x,row.y,w,24},"Smaller")) --paint->radius;
        if (sandbox3d_model_button(state,"uv_radius_reset",
            (henka_ui_rect){row.x+w+4,row.y,w,24},label)) paint->radius=0;
        if (paint->radius<sandbox3d_paint_full_radius() && sandbox3d_model_button(state,"uv_larger",
            (henka_ui_rect){row.x+2*w+8,row.y,w,24},"Larger")) ++paint->radius;
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28,1,&row) &&
        sandbox3d_model_button(state,"uv_apply_color",row,"Apply Paint to Base Color"))
    {
        const henka_result result = sandbox3d_apply_paint_material(state);
        if (result == HENKA_SUCCESS)
            sandbox3d_set_status(state,false,"Paint applied to base color. Save Asset to persist.");
        else if (result == HENKA_ERROR_INVALID_STATE &&
            !sandbox3d_authoring_paint_uses_default_uv0(state->authoring_object))
            sandbox3d_set_status(state,true,"Atlas paint requires the default material base color to use UV0.");
        else if (result == HENKA_ERROR_INVALID_STATE)
            sandbox3d_set_status(state,true,"Finish previews and use Own Material before applying paint.");
        else sandbox3d_set_statusf(state,true,false,"Paint assignment failed: %s",henka_result_to_string(result));
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28,1,&row))
    {
        const float w = (row.width-8)/3;
        char label[64];
        (void)snprintf(label,sizeof(label),"Layer %zu/%zu",paint->active+1,paint->extra+1);
        if (sandbox3d_model_button(state,"uv_layer_select",(henka_ui_rect){row.x,row.y,w,24},label))
        {
            state->paint_drag.captured = false;
            paint->active = paint->active == paint->extra ? 0 : paint->active+1;
        }
        if (sandbox3d_model_button(state,"uv_layer_add",(henka_ui_rect){row.x+w+4,row.y,w,24},"Add"))
            sandbox3d_layer_action(state,paint,SANDBOX3D_LAYER_ADD);
        if (sandbox3d_model_button(state,"uv_layer_hide",(henka_ui_rect){row.x+2*w+8,row.y,w,24},
            sandbox3d_layer_hidden(paint,paint->active) ? "Show" : "Hide"))
            sandbox3d_layer_action(state,paint,SANDBOX3D_LAYER_VISIBILITY);
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28,1,&row))
    {
        const float w = (row.width-4)/2;
        if (sandbox3d_model_button(state,"uv_layer_duplicate",(henka_ui_rect){row.x,row.y,w,24},"Duplicate"))
            sandbox3d_layer_action(state,paint,SANDBOX3D_LAYER_DUPLICATE);
        if (paint->active && !sandbox3d_layer_hidden(paint,paint->active) &&
            !sandbox3d_layer_hidden(paint,paint->active-1) &&
            sandbox3d_model_button(state,"uv_layer_merge",(henka_ui_rect){row.x+w+4,row.y,w,24},"Merge Down"))
            sandbox3d_layer_action(state,paint,SANDBOX3D_LAYER_MERGE_DOWN);
    }
    if (!sandbox3d_layer_hidden(paint,paint->active))
    {
        static const struct {
            const char* id;
            const char* label;
            sandbox3d_tile_transform operation;
        } controls[]={
            {"uv_paint_flip_x","Flip Horizontal",SANDBOX3D_FLIP_HORIZONTAL},
            {"uv_paint_flip_y","Flip Vertical",SANDBOX3D_FLIP_VERTICAL},
            {"uv_paint_left","Rotate Left",SANDBOX3D_ROTATE_COUNTERCLOCKWISE},
            {"uv_paint_right","Rotate Right",SANDBOX3D_ROTATE_CLOCKWISE}
        };
        for (size_t i=0;i<sizeof(controls)/sizeof(controls[0]);i+=2)
        {
            if (!sandbox3d_details_flow_next_row(state,viewport,28,1,&row)) continue;
            const float w=(row.width-4)/2;
            for (size_t k=i;k<i+2;++k)
            {
                const float x=k==i ? row.x : row.x+w+4;
                if (sandbox3d_model_button(state,controls[k].id,(henka_ui_rect){x,row.y,w,24},controls[k].label))
                {
                    state->paint_drag.captured=false;
                    const henka_result r=sandbox3d_transform_layer(paint,controls[k].operation);
                    if (r!=HENKA_SUCCESS)
                        sandbox3d_set_statusf(state,true,false,"Layer unchanged: %s",henka_result_to_string(r));
                }
            }
        }
    }
    if (paint->active && sandbox3d_details_flow_next_row(state,viewport,28,1,&row))
    {
        const float w = (row.width-8)/3;
        if (paint->active < paint->extra &&
            sandbox3d_model_button(state,"uv_layer_raise",(henka_ui_rect){row.x,row.y,w,24},"Raise"))
            sandbox3d_layer_action(state,paint,SANDBOX3D_LAYER_RAISE);
        if (paint->active > 1 &&
            sandbox3d_model_button(state,"uv_layer_lower",(henka_ui_rect){row.x+w+4,row.y,w,24},"Lower"))
            sandbox3d_layer_action(state,paint,SANDBOX3D_LAYER_LOWER);
        if (sandbox3d_model_button(state,"uv_layer_delete",(henka_ui_rect){row.x+2*w+8,row.y,w,24},"Delete"))
            sandbox3d_layer_action(state,paint,SANDBOX3D_LAYER_DELETE);
    }
    if (sandbox3d_details_flow_next_row(state,viewport,28,1,&row))
    {
        const float w=(row.width-12)/4;
        if (sandbox3d_model_button(state,"uv_ink",(henka_ui_rect){row.x,row.y,w,24},
            state->ink?"Ink":"Erase")) state->ink=(state->ink+1U)%16U;
        if (state->ink) (void)henka_ui_overlay_rect(state->ui,
            (henka_ui_rect){row.x+w-12,row.y+6,10,12},sandbox3d_ink_color(state->ink));
        if (sandbox3d_model_button(state,"uv_undo",(henka_ui_rect){row.x+w+4,row.y,w,24},"Undo"))
            (void)sandbox3d_paint_move_history(paint,true);
        if (sandbox3d_model_button(state,"uv_redo",(henka_ui_rect){row.x+2*w+8,row.y,w,24},"Redo"))
            (void)sandbox3d_paint_move_history(paint,false);
        if (sandbox3d_model_button(state,"uv_tga",(henka_ui_rect){row.x+3*w+12,row.y,w,24},"TGA"))
        {
            char* path=NULL;
            henka_result r=sandbox3d_resolve_authoring_geometry_path(state->engine,state,
                sandbox3d_authoring_object_get_entity(state->authoring_object),".tga",&path);
            if (r==HENKA_SUCCESS)
            {
                sandbox3d_tile output;
                sandbox3d_paint_composite(paint,NULL,&output);
                r=sandbox3d_tile_export(&output,path);
            }
            sandbox3d_set_statusf(state,r!=HENKA_SUCCESS,false,"Texture export: %s",
                r==HENKA_SUCCESS?path:henka_result_to_string(r));
            henka_free(path);
        }
    }
}

static bool sandbox3d_paint_canvas(sandbox3d_state* state,henka_ui_rect rect,
    henka_ui_interaction_state interaction,henka_vec2 mouse,bool inside)
{
    sandbox3d_paint* paint=sandbox3d_authoring_paint(state->authoring_object);
    sandbox3d_uv_drag* drag=&state->paint_drag;
    const sandbox3d_uv_drag now={.frame=henka_engine_get_frame_index(state->engine),
        .owner=sandbox3d_authoring_object_get_entity(state->authoring_object),
        .revision=sandbox3d_authoring_object_get_geometry_revision(state->authoring_object),
        .paint_owner=(uintptr_t)paint,.paint_revision=paint->edit_revision,.paint_layer=paint->active,
        .mode=state->ink + (paint->fill_mode ? 16U : 0U) + 32U*paint->radius,.hit=0,.rect=rect,.start=mouse};
    henka_vec2 unused;
    const sandbox3d_uv_gesture g=sandbox3d_uv_drag_step(drag,now,interaction,
        inside && !sandbox3d_layer_hidden(paint,paint->active) && !henka_input_was_key_pressed(state->engine,HENKA_KEY_ESCAPE),&unused);
    const bool commit=g==SANDBOX3D_UV_PICK || g==SANDBOX3D_UV_MOVE;
    const float step=rect.width/SANDBOX3D_TILE;
    const sandbox3d_tile* candidate = NULL;
    if (drag->captured || commit)
    {
        const int x=(int)fminf(SANDBOX3D_TILE-1,(mouse.x-rect.x)/step);
        const int y=(int)fminf(SANDBOX3D_TILE-1,(mouse.y-rect.y)/step);
        if (interaction.pressed)
        {
            state->paint_candidate=*sandbox3d_active_tile(paint);
            state->paint_x=x;
            state->paint_y=y;
        }
        /* Fill stays anchored to the pressed texel even if release crosses a boundary. */
        const bool valid = paint->fill_mode
            ? (!interaction.pressed || sandbox3d_paint_fill(&state->paint_candidate, x, y, state->ink))
            : sandbox3d_paint_brush(&state->paint_candidate,state->paint_x,state->paint_y,x,y,state->ink,paint->radius);
        if (!valid)
        {drag->captured=false;return false;}
        state->paint_x=x;
        state->paint_y=y;
        candidate=&state->paint_candidate;
    }
    if (!candidate && state->projection.active && state->projection.layer==paint->active &&
        state->projection.paint_owner==(uintptr_t)paint && state->projection.paint_revision==paint->edit_revision &&
        state->projection.owner==sandbox3d_authoring_object_get_entity(state->authoring_object))
        candidate=&state->projection.candidate;
    sandbox3d_tile composite;
    sandbox3d_paint_composite(paint,candidate,&composite);
    const sandbox3d_tile* view = &composite;
    for (unsigned y=0;y<SANDBOX3D_TILE;++y)
    for (unsigned x=0;x<SANDBOX3D_TILE;)
    {
        const unsigned ink=view->pixel[y][x];
        unsigned end=x+1;
        while (end<SANDBOX3D_TILE && view->pixel[y][end]==ink) ++end;
        if (ink && henka_ui_overlay_rect(state->ui,(henka_ui_rect){
            rect.x+(float)x*step,rect.y+(float)y*step,(float)(end-x)*step,step},
            sandbox3d_ink_color(ink))!=HENKA_SUCCESS)
        {drag->captured=false;return false;}
        x=end;
    }
    if (commit)
    {
        const henka_result result = sandbox3d_paint_commit(paint, candidate);
        if (result != HENKA_SUCCESS)
            sandbox3d_set_statusf(state, true, false, "Stroke discarded: %s", henka_result_to_string(result));
    }
    return true;
}

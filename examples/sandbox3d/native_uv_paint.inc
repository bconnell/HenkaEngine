static henka_vec4 sandbox3d_ink_color(unsigned ink)
{
    const uint32_t c=sandbox3d_ink(ink);
    return (henka_vec4){(float)(c>>16)/255.0f,(float)((c>>8)&255U)/255.0f,(float)(c&255U)/255.0f,1};
}

static void sandbox3d_paint_controls(sandbox3d_state* state,henka_ui_rect viewport)
{
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state,viewport,28,1,&row) &&
        sandbox3d_model_button(state,"uv_paint_mode",row,state->painting?"Paint 64: On":"Paint 64: Off"))
    {
        state->painting=!state->painting;
        state->paint_drag.captured=state->uv_drag.captured=false;
        if (!state->ink) state->ink=2;
    }
    if (!state->painting) return;
    sandbox3d_paint* paint=sandbox3d_authoring_paint(state->authoring_object);
    if (sandbox3d_details_flow_next_row(state,viewport,28,1,&row))
    {
        const float w=(row.width-8)/3;
        if (sandbox3d_model_button(state,"uv_ink",(henka_ui_rect){row.x,row.y,w,24},
            state->ink?"Ink":"Erase")) state->ink=(state->ink+1U)%16U;
        if (state->ink) (void)henka_ui_overlay_rect(state->ui,
            (henka_ui_rect){row.x+w-12,row.y+6,10,12},sandbox3d_ink_color(state->ink));
        if (sandbox3d_model_button(state,"uv_undo",(henka_ui_rect){row.x+w+4,row.y,w,24},"Undo/Redo"))
            sandbox3d_paint_swap(paint);
        if (sandbox3d_model_button(state,"uv_tga",(henka_ui_rect){row.x+2*w+8,row.y,w,24},"TGA"))
        {
            char* path=NULL;
            henka_result r=sandbox3d_resolve_authoring_geometry_path(state->engine,state,
                sandbox3d_authoring_object_get_entity(state->authoring_object),".tga",&path);
            if (r==HENKA_SUCCESS) r=sandbox3d_tile_export(&paint->image,path);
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
        .mode=state->ink,.hit=0,.rect=rect,.start=mouse};
    henka_vec2 unused;
    const sandbox3d_uv_gesture g=sandbox3d_uv_drag_step(drag,now,interaction,
        inside && !henka_input_was_key_pressed(state->engine,HENKA_KEY_ESCAPE),&unused);
    const bool commit=g==SANDBOX3D_UV_PICK || g==SANDBOX3D_UV_MOVE;
    const float step=rect.width/SANDBOX3D_TILE;
    const sandbox3d_tile* view=&paint->image;
    if (drag->captured || commit)
    {
        const int x=(int)fminf(SANDBOX3D_TILE-1,(mouse.x-rect.x)/step);
        const int y=(int)fminf(SANDBOX3D_TILE-1,(mouse.y-rect.y)/step);
        if (interaction.pressed)
        {
            state->paint_candidate=paint->image;
            state->paint_x=x;
            state->paint_y=y;
        }
        if (!sandbox3d_paint_line(&state->paint_candidate,state->paint_x,state->paint_y,x,y,state->ink))
        {drag->captured=false;return false;}
        state->paint_x=x;
        state->paint_y=y;
        view=&state->paint_candidate;
    }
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
    if (commit && memcmp(view,&paint->image,sizeof(*view))!=0)
    {
        paint->previous=paint->image;
        paint->image=*view;
        paint->history=true;
    }
    return true;
}

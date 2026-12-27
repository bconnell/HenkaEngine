/* Keep the working copy separate until release. A missed hit interrupts
 * interpolation while preserving earlier samples in the same gesture. */
static bool sandbox3d_update_projection(sandbox3d_state* state, bool allowed,
    bool pressed, bool down, bool released, henka_vec2 mouse)
{
    sandbox3d_projection_stroke* stroke = &state->projection;
    const bool continuing = stroke->active;
    if (!continuing && (!pressed || !state->project_ink)) return false;
    state->project_ink = false;
    const henka_viewport bounds = state->frame_layout.scene_viewport;
    const uint64_t frame = henka_engine_get_frame_index(state->engine);
    henka_transform transform;
    if (!allowed || (!pressed && !down && !released) ||
        henka_scene_get_entity_world_transform(state->scene,state->project_owner,&transform)!=HENKA_SUCCESS ||
        (continuing && (pressed || frame-state->projection_frame!=1U ||
            state->projection_bounds.x!=bounds.x || state->projection_bounds.y!=bounds.y ||
            state->projection_bounds.width!=bounds.width || state->projection_bounds.height!=bounds.height ||
            !sandbox3d_skin_same_camera(&state->camera,&state->projection_camera) ||
            !sandbox3d_skin_same_transform(transform,state->projection_transform))))
    {
        stroke->active = false;
        if (continuing) sandbox3d_set_status(state,false,"Projection cancelled. No pixels changed.");
        return continuing;
    }
    state->projection_frame = frame;
    if (!continuing)
    {
        state->projection_camera = state->camera;
        state->projection_transform = transform;
        state->projection_bounds = bounds;
    }
    henka_result result = HENKA_SUCCESS;
    if (!continuing || mouse.x!=state->projection_mouse.x || mouse.y!=state->projection_mouse.y)
    {
        henka_vec2 local = {0};
        henka_ray ray = {0};
        state->projection_mouse = mouse;
        result = henka_viewport_window_to_local(bounds,mouse,&local);
        if (result == HENKA_SUCCESS)
            result = henka_camera_screen_point_to_ray(&state->camera,bounds.width,bounds.height,local,&ray);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_projection_sample(stroke,state->authoring_object,ray,FLT_MAX,state->ink);
            if (continuing && result == HENKA_ERROR_UNKNOWN) result = HENKA_SUCCESS;
        }
    }
    if (result == HENKA_SUCCESS && released)
    {
        result = sandbox3d_projection_commit(stroke,state->authoring_object);
        if (result == HENKA_SUCCESS)
            sandbox3d_set_status(state,false,"Projected onto active layer. Apply Paint to update the material.");
    }
    if (result != HENKA_SUCCESS)
    {
        stroke->active = false;
        sandbox3d_set_statusf(state,true,false,"Projection discarded. %s",henka_result_to_string(result));
    }
    return true;
}

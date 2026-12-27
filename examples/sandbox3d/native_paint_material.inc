/* Material history borrows immutable manager textures. The recipe travels
 * with the texture, independent of later edits to the working layers. */

static bool sandbox3d_is_paint_path(const char* path)
{
    return path && strncmp(path,SANDBOX3D_PAINT_PREFIX,sizeof(SANDBOX3D_PAINT_PREFIX)-1)==0;
}

static henka_result sandbox3d_paint_texture(henka_engine* engine, const sandbox3d_tile* image,
    const char* expected, henka_texture** output)
{
    if (!output || !engine || !sandbox3d_tile_valid(image)) return HENKA_ERROR_INVALID_ARGUMENT;
    *output = NULL;
    henka_asset_manager* assets = henka_engine_get_asset_manager(engine);
    if (!assets) return HENKA_ERROR_INVALID_STATE;
    char identity[96];
    sandbox3d_paint_identity(image,identity,sizeof(identity));
    if (expected && strcmp(identity,expected)!=0) return HENKA_ERROR_ASSET_SOURCE;
    if (sandbox3d_native_runtime_texture_exists(assets,identity))
    {
        henka_texture* cached = NULL;
        const void* recipe = NULL;
        size_t size = 0;
        henka_result result = henka_assets_load_texture(assets,identity,&cached);
        if (result == HENKA_SUCCESS)
            result = henka_assets_get_runtime_texture_recipe(assets,cached,&recipe,&size);
        if (result != HENKA_SUCCESS) return result;
        /* The key is only an index. Never accept a different image on collision. */
        if (size != sizeof(*image) || memcmp(recipe,image,size)!=0) return HENKA_ERROR_ASSET_SOURCE;
        *output = cached;
        return HENKA_SUCCESS;
    }
    unsigned char rgba[SANDBOX3D_TILE*SANDBOX3D_TILE*4];
    sandbox3d_tile_rgba(image, true, rgba);
    const henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();
    henka_texture* texture = NULL;
    henka_result result = henka_texture_create_from_rgba8_with_descriptor(engine,
        SANDBOX3D_TILE,SANDBOX3D_TILE,rgba,&descriptor,&texture);
    if (result == HENKA_SUCCESS)
        result = henka_assets_adopt_runtime_texture_with_recipe(
            assets,identity,texture,image,sizeof(*image),output);
    if (result != HENKA_SUCCESS) henka_texture_destroy(texture);
    return result;
}

static henka_result sandbox3d_apply_paint_material(sandbox3d_state* state)
{
    const henka_entity entity = sandbox3d_authoring_object_get_entity(state->authoring_object);
    sandbox3d_material_editor_binding* binding = sandbox3d_find_material_binding(state,entity);
    if (!binding || !binding->instance || !binding->asset || binding->instance->definition != binding->asset ||
        entity != state->native_authoring_material_entity || !state->native_authoring_material_asset ||
        sandbox3d_authoring_object_has_preview(state->authoring_object))
        return HENKA_ERROR_INVALID_STATE;
    sandbox3d_tile image;
    sandbox3d_paint_composite(sandbox3d_authoring_paint(state->authoring_object),NULL,&image);
    henka_texture* texture = NULL;
    henka_result result = sandbox3d_paint_texture(state->engine,&image,NULL,&texture);
    if (result != HENKA_SUCCESS) return result;
    const henka_material_instance previous = *binding->instance;
    henka_material_instance candidate = previous;
    result = henka_assets_material_instance_set_texture(
        &candidate,HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR,texture);
    if (result == HENKA_SUCCESS)
        result = henka_assets_apply_material_instance_to_entity(&candidate,state->scene,entity);
    if (result == HENKA_SUCCESS)
    {
        *binding->instance = candidate;
        sandbox3d_material_history_push_undo(binding,&previous);
    }
    return result;
}

#include "authoring_asset_commands.h"

#include <stdio.h>
#include <string.h>

static bool sandbox3d_authoring_asset_commands_is_primitive_action(
    sandbox3d_authoring_asset_ui_action action)
{
    return action >= SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_BOX &&
        action <= SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_VESSEL;
}

henka_result sandbox3d_authoring_asset_commands_get_manifest_path(
    const char* asset_name,
    char* output,
    size_t output_capacity)
{
    int length;

    if (!sandbox3d_authoring_asset_document_name_is_valid(asset_name) ||
        output == NULL ||
        output_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    length = snprintf(output, output_capacity, "saves/%s.asset", asset_name);
    if (length <= 0 || (size_t)length >= output_capacity)
    {
        output[0] = '\0';
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_authoring_asset_commands_new_asset(
    sandbox3d_authoring_asset_ui* ui,
    henka_engine* engine,
    henka_scene* scene,
    const char* asset_name)
{
    sandbox3d_authoring_asset_ui_request request;

    if (ui == NULL || engine == NULL || scene == NULL ||
        !sandbox3d_authoring_asset_document_name_is_valid(asset_name))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(&request, 0, sizeof(request));
    request.action = SANDBOX3D_AUTHORING_ASSET_UI_ACTION_NEW_ASSET;
    request.name = asset_name;
    return sandbox3d_authoring_asset_ui_execute(ui, engine, scene, &request);
}

static henka_result sandbox3d_authoring_asset_commands_add_part(
    sandbox3d_authoring_asset_ui* ui,
    henka_engine* engine,
    henka_scene* scene,
    const char* asset_name,
    sandbox3d_authoring_asset_ui_action action,
    const char* part_prefix,
    const sandbox3d_authoring_asset_ui_request* specialized,
    size_t* out_part_index)
{
    sandbox3d_authoring_asset_ui_request request;
    sandbox3d_authoring_asset_document* document;
    char part_name[64];
    int name_length;
    bool created_here = false;
    henka_result result;
    size_t part_count;

    if (ui == NULL || engine == NULL || scene == NULL ||
        !sandbox3d_authoring_asset_document_name_is_valid(asset_name) ||
        part_prefix == NULL ||
        part_prefix[0] == '\0' || out_part_index == NULL ||
        (specialized == NULL && !sandbox3d_authoring_asset_commands_is_primitive_action(action)) ||
        (specialized != NULL && (sandbox3d_authoring_asset_commands_is_primitive_action(action) ||
            specialized->action != action)))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_part_index = SIZE_MAX;

    document = (sandbox3d_authoring_asset_document*)
        sandbox3d_authoring_asset_ui_get_document(ui);
    if (document == NULL)
    {
        result = sandbox3d_authoring_asset_commands_new_asset(
            ui, engine, scene, asset_name);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        created_here = true;
        document = (sandbox3d_authoring_asset_document*)
            sandbox3d_authoring_asset_ui_get_document(ui);
    }
    if (document == NULL)
    {
        return HENKA_ERROR_UNKNOWN;
    }
    if (strcmp(
            sandbox3d_authoring_asset_document_get_name(document),
            asset_name) != 0)
    {
        if (created_here)
        {
            sandbox3d_authoring_asset_ui_destroy(ui);
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    name_length = snprintf(
        part_name,
        sizeof(part_name),
        "%s_%zu",
        part_prefix,
        sandbox3d_authoring_asset_document_get_part_count(document) + 1U);
    if (name_length <= 0 || (size_t)name_length >= sizeof(part_name))
    {
        if (created_here)
        {
            sandbox3d_authoring_asset_ui_destroy(ui);
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    request = specialized != NULL ? *specialized : (sandbox3d_authoring_asset_ui_request){0};
    request.action = action;
    request.name = part_name;
    request.history_steps = 0U;
    request.primitive.width = 1.0f;
    request.primitive.height = 1.0f;
    request.primitive.depth = 1.0f;
    request.primitive.radius = 0.5f;
    request.primitive.minor_radius = 0.2f;
    /* New native assets should begin with a smooth, authorable surface while
     * keeping the default lightweight. Higher segment counts remain available
     * through the configured authoring primitive request. */
    request.primitive.segments = 32U;
    request.primitive.latitude_segments = 24U;
    request.primitive.subdivisions = 8U;
    if (action == SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_CYLINDER ||
        action == SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_CONE)
    {
        request.primitive.height = 2.0f;
    }

    if (action == SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_CONE)
        request.primitive.subdivisions = 4U;
    if (action == SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_TREE)
    {
        request.primitive.height = 4.0f;
        request.primitive.radius = 0.22f;
        request.primitive.width = 3.2f;
        request.primitive.segments = 8U;
        request.primitive.subdivisions = 7U;
    }
    else if (action == SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_VESSEL)
    {
        request.primitive.width = 0.32f;
        request.primitive.radius = 0.25f;
        request.primitive.height = 0.4f;
        request.primitive.minor_radius = 0.02f;
    }
    else if (action == SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_GRASS)
    {
        request.primitive.height = 0.65f;
        request.primitive.radius = 0.32f;
        request.primitive.minor_radius = 0.07f;
        request.primitive.subdivisions = 16U;
    }

    result = sandbox3d_authoring_asset_ui_execute(ui, engine, scene, &request);
    if (result != HENKA_SUCCESS && created_here)
    {
        sandbox3d_authoring_asset_ui_destroy(ui);
    }
    if (result == HENKA_SUCCESS)
    {
        part_count = sandbox3d_authoring_asset_document_get_part_count(document);
        if (part_count == 0U)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        *out_part_index = part_count - 1U;
    }
    return result;
}

henka_result sandbox3d_authoring_asset_commands_add_primitive(
    sandbox3d_authoring_asset_ui* ui,henka_engine* engine,henka_scene* scene,
    const char* asset_name,sandbox3d_authoring_asset_ui_action action,
    const char* part_prefix,size_t* out_part_index)
{
    return sandbox3d_authoring_asset_commands_add_part(ui,engine,scene,asset_name,
        action,part_prefix,NULL,out_part_index);
}

henka_result sandbox3d_authoring_asset_commands_add_profile(
    sandbox3d_authoring_asset_ui* ui,henka_engine* engine,henka_scene* scene,
    const char* asset_name,const sandbox3d_authoring_profile_desc* profile,size_t* out_part_index)
{
    const sandbox3d_authoring_asset_ui_request request = {
        .action = SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_PROFILE, .profile = profile};
    return sandbox3d_authoring_asset_commands_add_part(ui,engine,scene,asset_name,
        request.action,"profile",&request,out_part_index);
}

henka_result sandbox3d_authoring_asset_commands_add_stairs(
    sandbox3d_authoring_asset_ui* ui,henka_engine* engine,henka_scene* scene,
    const char* asset_name,const henka_authoring_stairs_desc* desc,size_t* out_part_index)
{
    const sandbox3d_authoring_asset_ui_request request = {
        .action = SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_STAIRS, .stairs = desc};
    return sandbox3d_authoring_asset_commands_add_part(ui,engine,scene,asset_name,
        request.action,"stairs",&request,out_part_index);
}

henka_result sandbox3d_authoring_asset_commands_add_wall(
    sandbox3d_authoring_asset_ui* ui,henka_engine* engine,henka_scene* scene,
    const char* asset_name,const henka_authoring_wall_desc* desc,size_t* out_part_index)
{
    const sandbox3d_authoring_asset_ui_request request = {
        .action = SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_WALL, .wall = desc};
    return sandbox3d_authoring_asset_commands_add_part(ui,engine,scene,asset_name,
        request.action,"wall",&request,out_part_index);
}

henka_result sandbox3d_authoring_asset_commands_add_sweep(
    sandbox3d_authoring_asset_ui* ui,henka_engine* engine,henka_scene* scene,
    const char* asset_name,const sandbox3d_authoring_sweep_desc* desc,size_t* out_part_index)
{
    const sandbox3d_authoring_asset_ui_request request = {
        .action = SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_SWEEP, .sweep = desc};
    return sandbox3d_authoring_asset_commands_add_part(ui,engine,scene,asset_name,
        request.action,"sweep",&request,out_part_index);
}

henka_result sandbox3d_authoring_asset_commands_add_curbside(
    sandbox3d_authoring_asset_ui* ui,henka_engine* engine,henka_scene* scene,
    const char* asset_name,const henka_authoring_curbside_desc* desc,size_t* out_part_index)
{
    const sandbox3d_authoring_asset_ui_request request = {
        .action = SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_CURBSIDE, .curbside = desc};
    return sandbox3d_authoring_asset_commands_add_part(ui,engine,scene,asset_name,
        request.action,"curbside",&request,out_part_index);
}

henka_result sandbox3d_authoring_asset_commands_save(
    sandbox3d_authoring_asset_ui* ui,
    henka_engine* engine)
{
    sandbox3d_authoring_asset_document* document;
    char relative_manifest_path[128];
    henka_result result;

    if (ui == NULL || engine == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document = ui->document;
    if (document == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_authoring_asset_commands_get_manifest_path(
        sandbox3d_authoring_asset_document_get_name(document),
        relative_manifest_path,
        sizeof(relative_manifest_path));
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    return sandbox3d_authoring_asset_document_save(
        document,
        henka_engine_get_user_data_base_path(engine),
        relative_manifest_path);
}

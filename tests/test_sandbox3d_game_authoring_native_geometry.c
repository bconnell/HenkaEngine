/* Coordinator integration: no render substitutes in the hosted client lane. */
#include <henka/authoring_modeling.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include "../examples/sandbox3d/game_authoring.h"
#include "../examples/sandbox3d/native_paint_texture.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define CREATE_DIRECTORY(p) _mkdir(p)
#define REMOVE_DIRECTORY(p) _rmdir(p)
#define PROCESS_ID() _getpid()
#else
#include <sys/stat.h>
#include <unistd.h>
#define CREATE_DIRECTORY(p) mkdir(p,0700)
#define REMOVE_DIRECTORY(p) rmdir(p)
#define PROCESS_ID() getpid()
#endif
int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    char root[96];
    unsigned int attempt=0;
    for (;attempt<128U;++attempt)
    {
        assert(snprintf(root,sizeof(root),"game-native-scene-%lu-%u",(unsigned long)PROCESS_ID(),attempt)>0);
        if (CREATE_DIRECTORY(root)==0) break;
    }
    assert(attempt<128U);
    henka_scene* scene=NULL;
    sandbox3d_game_authoring* coordinator=NULL;
    henka_authoring_mesh *box=NULL,*plane=NULL;
    henka_scene_document* disk=NULL;
    const henka_authoring_mesh_desc desc={16,32,16,4};
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_create(scene,"",&coordinator)==HENKA_SUCCESS);
    const henka_entity wall=henka_scene_create_entity_named(scene,"Wall");
    const henka_entity floor=henka_scene_create_entity_named(scene,"Floor");
    henka_scene_document_id wall_id=0,floor_id=0;
    assert(wall!=HENKA_INVALID_ENTITY && floor!=HENKA_INVALID_ENTITY);
    assert(sandbox3d_game_authoring_register_entity(coordinator,wall,&wall_id)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_register_entity(coordinator,floor,&floor_id)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create_box(&desc,2,3,4,&box)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create_plane(&desc,5,6,&plane)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry sources[]={{wall_id,box,NULL},{floor_id,plane,NULL}};
    assert(sandbox3d_game_authoring_save_as_native_geometry(coordinator,root,"scene.hscene",sources,2)==HENKA_SUCCESS);
    bool dirty=true;
    assert(sandbox3d_game_authoring_has_unsaved_changes(coordinator,&dirty)==HENKA_SUCCESS && !dirty);
    henka_scene_document_object old_wall,old_floor,current;
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,wall,&wall_id,&old_wall)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,floor,&floor_id,&old_floor)==HENKA_SUCCESS);
    assert(old_wall.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH);
    assert(old_floor.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH);
    char* old_wall_path=NULL;
    char* old_floor_path=NULL;
    assert(henka_path_resolve_confined(root,old_wall.source.path,&old_wall_path)==HENKA_SUCCESS);
    assert(henka_path_resolve_confined(root,old_floor.source.path,&old_floor_path)==HENKA_SUCCESS);
    /* Save As collision must restore the live document and saved snapshot. */
    henka_authoring_modifier_recipe working_recipe={0};
    sandbox3d_paint working_paint={0};
    working_paint.image.pixel[0][0]=7U;
    henka_settings* working_metadata=NULL;
    assert(sandbox3d_scene_metadata_encode(&working_recipe,&working_paint,NULL,&working_metadata)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry change={wall_id,plane,working_metadata};
    assert(sandbox3d_game_authoring_save_as_native_geometry(coordinator,root,"scene.hscene",&change,1)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,wall,&wall_id,&current)==HENKA_SUCCESS);
    assert(strcmp(current.source.path,old_wall.source.path)==0);
    assert(sandbox3d_game_authoring_has_unsaved_changes(coordinator,&dirty)==HENKA_SUCCESS && !dirty);
    assert(sandbox3d_game_authoring_save_native_geometry(coordinator,root,&change,1)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_has_unsaved_changes(coordinator,&dirty)==HENKA_SUCCESS && !dirty);
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,wall,&wall_id,&current)==HENKA_SUCCESS);
    assert(strcmp(current.source.path,old_wall.source.path)!=0);
    char* new_wall_path=NULL;
    assert(henka_path_resolve_confined(root,current.source.path,&new_wall_path)==HENKA_SUCCESS);
    char* new_metadata_path=NULL;
    assert(henka_path_resolve_confined(root,current.source.native_metadata_path,&new_metadata_path)==HENKA_SUCCESS);
    /* Unchanged source must not re-publish an externally corrupted sidecar. */
    henka_settings* corrupted=NULL;
    assert(henka_settings_create(&corrupted)==HENKA_SUCCESS);
    assert(henka_settings_load_file(corrupted,new_metadata_path)==HENKA_SUCCESS);
    assert(henka_settings_set_string(corrupted,"unknown.field","invalid")==HENKA_SUCCESS);
    assert(henka_settings_save_file(corrupted,new_metadata_path)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_save(coordinator,root)!=HENKA_SUCCESS);
    henka_settings_destroy(corrupted);
    assert(henka_settings_save_file(working_metadata,new_metadata_path)==HENKA_SUCCESS);
    henka_settings_destroy(working_metadata);
    assert(sandbox3d_game_authoring_save(coordinator,root)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&disk)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    henka_scene_document_object actual;
    assert(henka_scene_document_get_object(disk,wall_id,&actual)==HENKA_SUCCESS);
    assert(strcmp(actual.source.path,current.source.path)==0);
    assert(henka_scene_document_get_object(disk,floor_id,&actual)==HENKA_SUCCESS);
    assert(strcmp(actual.source.path,old_floor.source.path)==0);
    henka_authoring_mesh *restored=NULL;
    assert(henka_authoring_mesh_load_file_new(new_wall_path,&restored)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_get_counts(restored).vertices==4);
    henka_authoring_mesh_destroy(restored); restored=NULL;
    assert(henka_authoring_mesh_load_file_new(old_wall_path,&restored)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_get_counts(restored).vertices==8);
    henka_authoring_mesh_destroy(restored);
#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
    /* Hosted client lane rematerializes real render assets, then exercises
     * the actual Play clone. This is runtime ownership proof, not a visual
     * quality judgment or a complete game. */
    henka_engine_config config={0};
    config.application_name="Native scene geometry materialization";
    config.window_width=320;config.window_height=240;config.enable_vsync=false;
    /* CTest runs from the canonical build root, with assets staged there.
     * Do not resolve from the test executable's per-config directory. */
    config.asset_base_path=".";
    henka_engine* engine=NULL;
    henka_scene* reopened_scene=NULL;
    sandbox3d_game_authoring* reopened=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,
        &reopened_scene,&reopened)==HENKA_SUCCESS);
    henka_entity reopened_wall=HENKA_INVALID_ENTITY,reopened_floor=HENKA_INVALID_ENTITY;
    henka_mesh *wall_render=NULL,*floor_render=NULL;
    assert(sandbox3d_game_authoring_get_entity_for_document_id(reopened,wall_id,&reopened_wall)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(reopened,floor_id,&reopened_floor)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_mesh(reopened_scene,reopened_wall,&wall_render)==HENKA_SUCCESS && wall_render);
    assert(henka_scene_get_entity_mesh(reopened_scene,reopened_floor,&floor_render)==HENKA_SUCCESS && floor_render);
    assert(sandbox3d_game_authoring_start_play(reopened)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(reopened);
    henka_mesh* play_wall=NULL;
    assert(play && play!=reopened_scene);
    assert(henka_scene_get_entity_mesh(play,reopened_wall,&play_wall)==HENKA_SUCCESS && play_wall==wall_render);
    assert(sandbox3d_game_authoring_stop_play(reopened)==HENKA_SUCCESS);
    /* Use a durable file-backed material definition and an immutable
     * independent applied tile. Reopen with a fresh asset manager. */
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_material material=henka_material_default();
    assert(henka_assets_load_shader(assets,"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    assert(henka_assets_save_native_material_file(assets,root,"native.material",&material)==HENKA_SUCCESS);
    henka_material_asset* material_asset=NULL;
    assert(henka_assets_load_native_material_asset(assets,root,"native.material",&material,&material_asset)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_material_asset(reopened_scene,reopened_wall,material_asset)==HENKA_SUCCESS);
    sandbox3d_tile painted={0};
    painted.pixel[0][0]=9U;
    henka_texture* texture=NULL;
    assert(sandbox3d_paint_texture(engine,&painted,NULL,&texture)==HENKA_SUCCESS);
    henka_material effective=material;
    effective.base_color_texture=texture;
    effective.use_texture=true;
    assert(henka_scene_apply_material_asset_override(reopened_scene,reopened_wall,material_asset,effective)==HENKA_SUCCESS);
    sandbox3d_paint editable={0};
    editable.image.pixel[0][0]=7U;
    henka_authoring_modifier_recipe recipe={0};
    henka_settings* metadata=NULL;
    assert(sandbox3d_scene_metadata_encode(&recipe,&editable,&painted,&metadata)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry painted_source={wall_id,plane,metadata};
    assert(sandbox3d_game_authoring_save_native_geometry(reopened,root,&painted_source,1)==HENKA_SUCCESS);
    henka_settings_destroy(metadata);
    henka_scene_document_object painted_doc;
    assert(sandbox3d_game_authoring_get_object_for_entity(reopened,reopened_wall,&wall_id,&painted_doc)==HENKA_SUCCESS);
    char *painted_mesh_path=NULL,*painted_metadata_path=NULL;
    assert(henka_path_resolve_confined(root,painted_doc.source.path,&painted_mesh_path)==HENKA_SUCCESS);
    assert(henka_path_resolve_confined(root,painted_doc.source.native_metadata_path,&painted_metadata_path)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(reopened);
    henka_scene_destroy(reopened_scene);
    henka_engine_destroy(engine);
    engine=NULL;reopened=NULL;reopened_scene=NULL;material_asset=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assets=henka_engine_get_asset_manager(engine);
    const henka_material_asset* absent_material=NULL;
    assert(henka_assets_get_material_asset_for_path(assets,"native.material",&absent_material)!=HENKA_SUCCESS);
    henka_asset_metadata absent={0};
    assert(henka_assets_get_texture_metadata_for_path(assets,painted_doc.renderer.base_color_texture_path,&absent)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&reopened_scene,&reopened)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(reopened,wall_id,&reopened_wall)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_material(reopened_scene,reopened_wall,&effective)==HENKA_SUCCESS && effective.base_color_texture);
    const void* restored_tile=NULL;size_t tile_bytes=0;
    assert(henka_assets_get_runtime_texture_recipe(assets,effective.base_color_texture,&restored_tile,&tile_bytes)==HENKA_SUCCESS);
    assert(tile_bytes==sizeof(painted) && memcmp(restored_tile,&painted,sizeof(painted))==0);
    assert(sandbox3d_game_authoring_start_play(reopened)==HENKA_SUCCESS);
    play=sandbox3d_game_authoring_get_play_scene(reopened);
    assert(henka_scene_get_entity_material(play,reopened_wall,&material)==HENKA_SUCCESS);
    assert(material.base_color_texture==effective.base_color_texture);
    assert(sandbox3d_game_authoring_stop_play(reopened)==HENKA_SUCCESS);
    /* Runtime definitions are separate from instance overrides. Save exact
     * base schema + applied paint and reopen with no cached definition. */
    const henka_material_asset* previous_definition=NULL;
    assert(henka_scene_get_entity_material_asset(reopened_scene,reopened_wall,&previous_definition)==HENKA_SUCCESS && previous_definition);
    henka_material runtime_base={0};
    assert(henka_assets_get_material_asset_material(previous_definition,&runtime_base)==HENKA_SUCCESS);
    runtime_base.roughness=0.25f;
    char temporary_name[]="Material";
    runtime_base.name=temporary_name;
    const char runtime_identity[]="runtime/native-authoring/fixture/material";
    henka_material_asset* runtime_asset=NULL;
    assert(henka_assets_adopt_runtime_material(assets,runtime_identity,&runtime_base,&runtime_asset)==HENKA_SUCCESS);
    temporary_name[0]='X';
    assert(henka_assets_get_material_asset_material(runtime_asset,&runtime_base)==HENKA_SUCCESS && !strcmp(runtime_base.name,"Material"));
    henka_material runtime_override=runtime_base;
    runtime_override.roughness=0.75f;
    runtime_override.base_color_texture=effective.base_color_texture;
    runtime_override.use_texture=true;
    assert(henka_scene_apply_material_asset_override(reopened_scene,reopened_wall,runtime_asset,runtime_override)==HENKA_SUCCESS);
    bool applied_runtime=false;
    sandbox3d_tile applied_runtime_tile={0};
    henka_settings* definition_settings=NULL;
    char identity[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    assert(sandbox3d_capture_scene_material(engine,reopened_scene,reopened_wall,&applied_runtime,&applied_runtime_tile,
        &definition_settings,identity,sizeof(identity))==HENKA_SUCCESS);
    assert(applied_runtime && definition_settings && !strcmp(identity,runtime_identity));
    henka_material decoded_base={0};
    assert(henka_assets_decode_native_material_settings(assets,definition_settings,&runtime_base,&decoded_base)==HENKA_SUCCESS);
    assert(decoded_base.roughness==0.25f && !decoded_base.base_color_texture);
    assert(henka_settings_set_string(definition_settings,"unknown.key","loss")==HENKA_SUCCESS);
    assert(henka_assets_decode_native_material_settings(assets,definition_settings,&runtime_base,&decoded_base)!=HENKA_SUCCESS);
    assert(decoded_base.roughness==0.25f);
    assert(henka_settings_remove(definition_settings,"unknown.key")==HENKA_SUCCESS);
    metadata=NULL;
    assert(sandbox3d_scene_metadata_encode_full(&recipe,&editable,&applied_runtime_tile,definition_settings,identity,&metadata)==HENKA_SUCCESS);
    henka_settings_destroy(definition_settings);
    const sandbox3d_project_native_geometry runtime_source={wall_id,plane,metadata};
    assert(sandbox3d_game_authoring_save_native_geometry(reopened,root,&runtime_source,1)==HENKA_SUCCESS);
    henka_settings_destroy(metadata);
    henka_scene_document_object runtime_doc;
    assert(sandbox3d_game_authoring_get_object_for_entity(reopened,reopened_wall,&wall_id,&runtime_doc)==HENKA_SUCCESS);
    char *runtime_mesh_path=NULL,*runtime_metadata_path=NULL;
    assert(henka_path_resolve_confined(root,runtime_doc.source.path,&runtime_mesh_path)==HENKA_SUCCESS);
    assert(henka_path_resolve_confined(root,runtime_doc.source.native_metadata_path,&runtime_metadata_path)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(reopened);
    henka_scene_destroy(reopened_scene);
    henka_engine_destroy(engine);
    engine=NULL;reopened=NULL;reopened_scene=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assets=henka_engine_get_asset_manager(engine);
    absent_material=NULL;
    assert(henka_assets_get_material_asset_for_path(assets,runtime_identity,&absent_material)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&reopened_scene,&reopened)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(reopened,wall_id,&reopened_wall)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_material_asset(reopened_scene,reopened_wall,&previous_definition)==HENKA_SUCCESS && previous_definition);
    assert(henka_assets_get_material_asset_material(previous_definition,&runtime_base)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_material(reopened_scene,reopened_wall,&runtime_override)==HENKA_SUCCESS);
    assert(runtime_base.roughness==0.25f && !runtime_base.base_color_texture &&
        runtime_override.roughness==0.75f && runtime_override.base_color_texture);
    assert(henka_assets_get_runtime_texture_recipe(assets,runtime_override.base_color_texture,&restored_tile,&tile_bytes)==HENKA_SUCCESS);
    assert(tile_bytes==sizeof(painted) && !memcmp(restored_tile,&painted,sizeof(painted)));
    henka_material_instance reopened_instance;
    assert(henka_assets_capture_material_instance(reopened_scene,reopened_wall,&reopened_instance)==HENKA_SUCCESS);
    assert(reopened_instance.material.roughness==0.75f && reopened_instance.material.base_color_texture==runtime_override.base_color_texture);
    assert(henka_assets_material_instance_set_float(&reopened_instance,HENKA_MATERIAL_INSTANCE_METALLIC,0.5f)==HENKA_SUCCESS);
    assert(reopened_instance.material.roughness==0.75f && reopened_instance.material.base_color_texture==runtime_override.base_color_texture);
    assert(henka_assets_material_instance_reset_override(&reopened_instance,HENKA_MATERIAL_INSTANCE_ROUGHNESS)==HENKA_SUCCESS);
    assert(reopened_instance.material.roughness==0.25f && reopened_instance.material.base_color_texture==runtime_override.base_color_texture);
    /* A conflicting checkpoint may not replace a cached definition. */
    sandbox3d_native_scene_metadata conflict={0};
    henka_settings* runtime_settings=NULL;
    assert(sandbox3d_scene_metadata_load(root,&runtime_doc,&runtime_settings,&conflict)==HENKA_SUCCESS);
    assert(henka_settings_set_string(conflict.definition,"part.0.material.roughness","0.5")==HENKA_SUCCESS);
    assert(sandbox3d_restore_scene_material_definition(assets,&conflict,&runtime_base)!=HENKA_SUCCESS);
    assert(henka_assets_get_material_asset_material(previous_definition,&runtime_base)==HENKA_SUCCESS && runtime_base.roughness==0.25f);
    sandbox3d_scene_metadata_destroy(&conflict);henka_settings_destroy(runtime_settings);
    /* Entity identifiers can repeat across scenes. Content-derived definition
     * indexes reuse only exact base settings, independent of entity ID. */
    henka_material_asset *content_a=NULL,*content_b=NULL,*content_c=NULL;
    assert(sandbox3d_adopt_scene_editable_material(assets,&runtime_base,reopened_wall,&content_a)==HENKA_SUCCESS);
    assert(sandbox3d_adopt_scene_editable_material(assets,&runtime_base,reopened_floor,&content_b)==HENKA_SUCCESS && content_a==content_b);
    runtime_base.roughness=0.5f;
    assert(sandbox3d_adopt_scene_editable_material(assets,&runtime_base,reopened_wall,&content_c)==HENKA_SUCCESS && content_c!=content_a);
    assert(remove(runtime_mesh_path)==0 && remove(runtime_metadata_path)==0);
    henka_free(runtime_mesh_path);henka_free(runtime_metadata_path);
    assert(remove(painted_mesh_path)==0 && remove(painted_metadata_path)==0);
    henka_free(painted_mesh_path);henka_free(painted_metadata_path);
    char material_path[256];assert(snprintf(material_path,sizeof(material_path),"%s/native.material",root)>0);
    assert(remove(material_path)==0);
    sandbox3d_game_authoring_destroy(reopened);
    henka_scene_destroy(reopened_scene);
    henka_engine_destroy(engine);
#endif
    assert(remove(old_wall_path)==0 && remove(old_floor_path)==0 && remove(new_wall_path)==0 && remove(new_metadata_path)==0);
    henka_free(new_metadata_path);
    henka_free(old_wall_path);henka_free(old_floor_path);henka_free(new_wall_path);
    char path[256];
    assert(snprintf(path,sizeof(path),"%s/scene.hscene",root)>0);assert(remove(path)==0);
    assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0);assert(remove(path)==0);
    assert(REMOVE_DIRECTORY(root)==0);
    henka_scene_document_destroy(disk);
    sandbox3d_game_authoring_destroy(coordinator);
    henka_scene_destroy(scene);
    henka_authoring_mesh_destroy(box);henka_authoring_mesh_destroy(plane);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Game Authoring native geometry save and rollback PASS");
    return 0;
}

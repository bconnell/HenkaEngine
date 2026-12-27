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

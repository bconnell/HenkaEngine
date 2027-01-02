/* Actual startup transaction owner, saved geometry, cold manager, imported marker and exact binding. */
static henka_engine* startup_test_engine(const char* root)
{
    henka_engine_config cfg={0};
    cfg.application_name="Native project startup transaction";
    cfg.asset_base_path=".";cfg.user_data_base_path=root;
    cfg.window_width=320;cfg.window_height=240;cfg.window_start_hidden=true;
    henka_engine* engine=NULL;
    if (henka_engine_create(&cfg,&engine)!=HENKA_SUCCESS) return NULL;
    return engine;
}
static void test_startup_native_material_case(const char* parent, bool valid)
{
    const size_t baseline=henka_memory_get_allocation_count();
    char path[256],finish[512],generation[512],saved_project[512];
    assert(snprintf(path,sizeof(path),"%s/startup-%s",parent,valid?"valid":"invalid")>0);
    assert(CREATE_DIRECTORY(path)==0);
    assert(snprintf(finish,sizeof(finish),"%s/finish.material",path)>0);
    henka_engine* engine=startup_test_engine(path);assert(engine);
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_material material=henka_material_default();
    assert(henka_assets_load_shader(assets,"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    material.roughness=.75f;
    assert(henka_assets_save_native_material_file(assets,path,"finish.material",&material)==HENKA_SUCCESS);
    henka_material_asset* section=NULL;
    assert(henka_assets_load_native_material_asset(assets,path,"finish.material",&material,&section)==HENKA_SUCCESS);
    henka_scene* scene=NULL;assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    henka_entity entity=henka_scene_create_entity_named(scene,"Native startup marker");
    henka_model_scene_data imported={0};
    assert(henka_model_scene_data_load_gltf("assets/models/henka_marker.gltf",&imported)==HENKA_SUCCESS && imported.primitive_count==1);
    sandbox3d_authoring_object* object=NULL;
    assert(sandbox3d_authoring_object_create_from_model_primitive(engine,scene,entity,&imported.primitives[0],8,&object)==HENKA_SUCCESS);
    const henka_authoring_mesh_desc capacity=henka_authoring_mesh_get_desc(sandbox3d_authoring_object_get_mesh(object));
    sandbox3d_authoring_object_destroy(object);object=NULL;
    henka_model_scene_data_destroy(&imported);
    henka_authoring_mesh* mesh=NULL;
    assert(henka_authoring_mesh_create_box(&capacity,1,1,1,&mesh)==HENKA_SUCCESS);
    henka_authoring_material_slot_id slot=0;
    assert(henka_authoring_mesh_add_material_slot(mesh,"finish.material",&slot)==HENKA_SUCCESS && slot);
    henka_authoring_face_id face=0;assert(henka_authoring_mesh_get_face_id_at(mesh,0,&face)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_set_face_material_region(mesh,face,17)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_set_region_material_slot(mesh,17,slot)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_create_from_mesh(engine,scene,entity,mesh,8,&object)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(mesh);
    henka_transform t=henka_transform_identity();t.position.x=12.5f;
    assert(henka_scene_set_entity_transform(scene,entity,t)==HENKA_SUCCESS);
    char* project=NULL;char* source_path=NULL;
    assert(henka_path_resolve_confined(henka_engine_get_user_data_base_path(engine),"legacy.project",&project)==HENKA_SUCCESS);
    assert(henka_path_resolve_confined(henka_engine_get_user_data_base_path(engine),"legacy.hams",&source_path)==HENKA_SUCCESS);
    henka_settings* settings=NULL;assert(henka_settings_create(&settings)==HENKA_SUCCESS);
    assert(henka_settings_set_int(settings,"material.version",valid?1:99)==HENKA_SUCCESS);
    assert(henka_settings_set_float(settings,"base_color.r",.2f)==HENKA_SUCCESS);
    assert(henka_settings_set_float(settings,"base_color.g",.3f)==HENKA_SUCCESS);
    assert(henka_settings_set_float(settings,"base_color.b",.4f)==HENKA_SUCCESS);
    assert(henka_settings_set_float(settings,"base_color.a",1)==HENKA_SUCCESS);
    assert(henka_settings_set_float(settings,"metallic",.1f)==HENKA_SUCCESS);
    assert(henka_settings_set_float(settings,"roughness",.375f)==HENKA_SUCCESS);
    assert(henka_settings_set_float(settings,"emissive_strength",0)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_save_project_with_metadata(object,project,source_path,settings)==HENKA_SUCCESS);
    assert(snprintf(generation,sizeof(generation),"%s",sandbox3d_authoring_object_get_source_path(object))>0);
    assert(snprintf(saved_project,sizeof(saved_project),"%s",project)>0);
    henka_free(project);henka_settings_destroy(settings);henka_free(source_path);
    sandbox3d_authoring_object_destroy(object);henka_scene_destroy(scene);henka_engine_destroy(engine);
    /* Truly new manager and production checked-in marker glTF fixture. */
    engine=startup_test_engine(path);assert(engine);assets=henka_engine_get_asset_manager(engine);
    const henka_material_asset* cold=NULL;
    assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&cold)==HENKA_ERROR_UNKNOWN && !cold);
    scene=NULL;object=NULL;
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    assert(henka_scene_create_entity_named(scene,"Native startup marker")==entity);
    henka_model_scene_data model={0};
    assert(henka_model_scene_data_load_gltf("assets/models/henka_marker.gltf",&model)==HENKA_SUCCESS && model.primitive_count==1);
    material=henka_material_default();
    assert(henka_assets_load_shader(assets,"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    material.roughness=.75f;
    henka_material_asset* original=NULL;
    assert(henka_assets_adopt_runtime_material(assets,"test/imported-marker.material",&material,&original)==HENKA_SUCCESS);
    assert(henka_scene_apply_material_asset_override(scene,entity,original,material)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_create_from_model_primitive(engine,scene,entity,&model.primitives[0],8,&object)==HENKA_SUCCESS);
    henka_mesh* prior_mesh=NULL;assert(henka_scene_get_entity_mesh(scene,entity,&prior_mesh)==HENKA_SUCCESS && prior_mesh);
    const uint64_t prior_geometry=sandbox3d_authoring_object_get_geometry_revision(object);
    const uint64_t prior_scene=henka_scene_get_render_revision(scene);
    sandbox3d_material_editor_binding bindings[2]={0};
    sandbox3d_material_editor_binding* binding=NULL;
    const henka_result restored=sandbox3d_restore_native_authoring_project(engine,scene,entity,object,saved_project,bindings,2,&binding);
    assert(valid ? restored==HENKA_SUCCESS : restored!=HENKA_SUCCESS);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(object));
    const henka_material_asset* actual=NULL;assert(henka_scene_get_entity_material_asset(scene,entity,&actual)==HENKA_SUCCESS);
    henka_material effective;assert(henka_scene_get_entity_material(scene,entity,&effective)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_transform(scene,entity,&t)==HENKA_SUCCESS);
    printf("WITNESS valid=%d vertices=%zu faces=%zu x=%.3f roughness=%.3f original_definition=%d\n",valid,counts.vertices,counts.faces,t.position.x,effective.roughness,actual==original);
    bool passed;
    if(valid) {
        assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&cold)==HENKA_SUCCESS && cold);
        henka_mesh* render=NULL;assert(henka_scene_get_entity_mesh(scene,entity,&render)==HENKA_SUCCESS && render);
        bool slot_found=false;
        for(size_t p=0;p<render->part_count;++p) for(size_t s=0;s<render->parts[p].draw_section_count;++s)
            if(render->parts[p].draw_sections[s].material_slot_id==slot && render->parts[p].draw_sections[s].material_asset==cold)slot_found=true;
        passed=counts.vertices==8 && counts.faces==6 && t.position.x==12.5f && effective.roughness==.375f && actual!=original &&
            binding && binding->asset==actual && binding->instance->definition==actual && slot_found;
    } else {
        henka_mesh* current=NULL;assert(henka_scene_get_entity_mesh(scene,entity,&current)==HENKA_SUCCESS);
        passed=counts.vertices==3 && counts.faces==1 && t.position.x==0 && effective.roughness==.75f && actual==original &&
            !binding && current==prior_mesh && sandbox3d_authoring_object_get_geometry_revision(object)==prior_geometry &&
            henka_scene_get_render_revision(scene)==prior_scene;
    }
    sandbox3d_authoring_object_destroy(object); sandbox3d_destroy_material_editor_bindings(bindings,2);
    henka_scene_destroy(scene);henka_model_scene_data_destroy(&model);henka_engine_destroy(engine);
    assert(remove(saved_project)==0 && remove(generation)==0 && remove(finish)==0);
    assert(REMOVE_DIRECTORY(path)==0);
    assert(henka_memory_get_allocation_count()==baseline);
    printf("Startup native material %s: %s\n",valid?"valid":"malformed",passed?"PASS":"FAIL");
    assert(passed);
}
static void test_startup_native_material_transaction(const char* root)
{
    test_startup_native_material_case(root,false);
    test_startup_native_material_case(root,true);
}

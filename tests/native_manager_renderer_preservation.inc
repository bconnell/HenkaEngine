#define MANAGER_TEST_OK(x) assert((x)==HENKA_SUCCESS)
/* Native manager-backed materials own effective shading; unchanged bindings
 * must not cause unrelated dormant inline renderer records to be rewritten. */
static void test_native_manager_renderer_preservation(const char* parent)
{
    char root[512], path[640];
    const int length=snprintf(root,sizeof(root),"%s/manager-renderer-preservation",parent);
    assert(length>0 && (size_t)length<sizeof(root) && CREATE_DIRECTORY(root)==0);
    const size_t before=henka_memory_get_allocation_count();
    henka_engine* engine=glass_test_engine(root);
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_material first,second;
    MANAGER_TEST_OK(henka_assets_load_builtin_native_material_template(assets,HENKA_MATERIAL_TYPE_LIT,&first));
    first.roughness=.25f;first.base_color=(henka_vec4){.8f,.2f,.1f,1.f};
    second=first;second.roughness=.41f;
    MANAGER_TEST_OK(henka_assets_save_native_material_file(assets,root,"first.material",&first));
    MANAGER_TEST_OK(henka_assets_save_native_material_file(assets,root,"second.material",&second));
    henka_material_asset *first_asset=NULL,*second_asset=NULL;
    MANAGER_TEST_OK(henka_assets_load_native_material_asset_builtin(assets,root,"first.material",&first_asset));
    MANAGER_TEST_OK(henka_assets_load_native_material_asset_builtin(assets,root,"second.material",&second_asset));

    henka_scene_document* document=NULL;
    MANAGER_TEST_OK(henka_scene_document_create(&document));
    henka_scene_document_object object=henka_scene_document_object_default();
    (void)snprintf(object.name,sizeof(object.name),"Borrowed native definition");
    object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
    object.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    object.source.primitive_dimensions=(henka_vec3){1,1,1};
    object.renderer.material_override=false;
    object.renderer.roughness=.83f;
    object.renderer.base_color=(henka_vec4){.1f,.3f,.7f,1.f};
    object.renderer.cast_shadows=false;
    (void)snprintf(object.renderer.material_path,sizeof(object.renderer.material_path),"first.material");
    henka_scene_document_id id=0;
    MANAGER_TEST_OK(henka_scene_document_add_object(document,&object,&id));
    MANAGER_TEST_OK(henka_scene_document_save_file(document,root,"scene.hscene"));
    henka_scene_document_destroy(document);document=NULL;
    henka_scene* scene=NULL;
    sandbox3d_game_authoring* authoring=NULL;
    MANAGER_TEST_OK(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&scene,&authoring));
    henka_entity entity=HENKA_INVALID_ENTITY;
    MANAGER_TEST_OK(sandbox3d_game_authoring_get_entity_for_document_id(authoring,id,&entity));
    henka_material actual;
    MANAGER_TEST_OK(henka_scene_get_entity_material(scene,entity,&actual));
    assert(actual.roughness==first.roughness && actual.base_color.x==first.base_color.x);
    MANAGER_TEST_OK(henka_scene_set_entity_renderer_enabled(scene,entity,false));
    MANAGER_TEST_OK(sandbox3d_game_authoring_save(authoring,root));
    MANAGER_TEST_OK(henka_scene_document_create(&document));
    MANAGER_TEST_OK(henka_scene_document_load_file(document,root,"scene.hscene"));
    henka_scene_document_object saved={0};
    MANAGER_TEST_OK(henka_scene_document_get_object(document,id,&saved));
    object.renderer.enabled=false;
    printf("manager renderer dormant original roughness %.9g saved %.9g, actual %.9g\n",
        (double)object.renderer.roughness,(double)saved.renderer.roughness,(double)actual.roughness);
    assert(!memcmp(&saved.renderer,&object.renderer,sizeof(saved.renderer)));
    henka_scene_document_destroy(document);document=NULL;

    /* An explicit instance override is not dormant state. */
    actual.roughness=.66f;
    MANAGER_TEST_OK(henka_scene_apply_material_asset_override(scene,entity,first_asset,actual));
    MANAGER_TEST_OK(sandbox3d_game_authoring_save(authoring,root));
    MANAGER_TEST_OK(henka_scene_document_create(&document));
    MANAGER_TEST_OK(henka_scene_document_load_file(document,root,"scene.hscene"));
    MANAGER_TEST_OK(henka_scene_document_get_object(document,id,&saved));
    assert(saved.renderer.material_override && saved.renderer.roughness==.66f);
    henka_scene_document_destroy(document);document=NULL;

    /* A changed native definition is captured, rather than preserving a
     * stale identity or its previous override values. */
    MANAGER_TEST_OK(henka_scene_set_entity_material(scene,entity,second));
    MANAGER_TEST_OK(henka_scene_set_entity_material_asset(scene,entity,second_asset));
    size_t refreshed=0U;
    MANAGER_TEST_OK(henka_assets_refresh_scene_material_bindings(assets,scene,&refreshed));
    MANAGER_TEST_OK(sandbox3d_game_authoring_save(authoring,root));
    MANAGER_TEST_OK(henka_scene_document_create(&document));
    MANAGER_TEST_OK(henka_scene_document_load_file(document,root,"scene.hscene"));
    MANAGER_TEST_OK(henka_scene_document_get_object(document,id,&saved));
    assert(!strcmp(saved.renderer.material_path,"second.material") &&
        !saved.renderer.material_override && saved.renderer.roughness==second.roughness);
    henka_scene_document_destroy(document);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);henka_engine_destroy(engine);
    engine=glass_test_engine(root);scene=NULL;authoring=NULL;
    /* A fresh manager receives the explicitly referenced ordinary native
     * file asset. No old material instance survives the engine lifetime. */
    second_asset=NULL;
    MANAGER_TEST_OK(henka_assets_load_native_material_asset_builtin(
        henka_engine_get_asset_manager(engine),root,"second.material",&second_asset));
    MANAGER_TEST_OK(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&scene,&authoring));
    MANAGER_TEST_OK(sandbox3d_game_authoring_get_entity_for_document_id(authoring,id,&entity));
    MANAGER_TEST_OK(henka_scene_get_entity_material(scene,entity,&actual));
    assert(actual.roughness==second.roughness);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==before);
    const char* files[]={"first.material","second.material","scene.hscene","henka.project"};
    for(size_t i=0;i<sizeof(files)/sizeof(files[0]);++i)
    {
        const int n=snprintf(path,sizeof(path),"%s/%s",root,files[i]);
        assert(n>0 && (size_t)n<sizeof(path));(void)remove(path);
    }
    assert(REMOVE_DIRECTORY(root)==0);
    printf("Native manager renderer preservation, actual visibility/override/identity edits and fresh-manager reopen PASS\n");
}
#undef MANAGER_TEST_OK

/* Native optical persistence regression, included by the existing graphical geometry CTest. */
enum { GLASS_TEST_SIDE = 16, GLASS_TEST_BYTES = GLASS_TEST_SIDE * GLASS_TEST_SIDE * 4 };

static bool glass_test_capture(henka_renderer* renderer,const henka_scene* scene,
    unsigned char pixels[GLASS_TEST_BYTES])
{
    for(unsigned frame=0;frame<3U;++frame)
    {
        if(henka_renderer_begin_frame(renderer)!=HENKA_SUCCESS) return false;
        henka_renderer_clear_frame(renderer);
        if(henka_renderer_draw_scene(renderer,scene)!=HENKA_SUCCESS)
        {
            (void)henka_renderer_abort_frame(renderer);
            return false;
        }
        if(frame==2U)
        {
            GLint prior=GL_BACK;
            glGetIntegerv(GL_READ_BUFFER,&prior);
            glReadBuffer(GL_BACK);
            glReadPixels((renderer->framebuffer_width-GLASS_TEST_SIDE)/2,
                (renderer->framebuffer_height-GLASS_TEST_SIDE)/2,
                GLASS_TEST_SIDE,GLASS_TEST_SIDE,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
            glReadBuffer((GLenum)prior);
            if(glGetError()!=GL_NO_ERROR)
            {
                (void)henka_renderer_abort_frame(renderer);
                return false;
            }
        }
        if(henka_renderer_end_frame(renderer)!=HENKA_SUCCESS) return false;
    }
    return true;
}

static int glass_test_max_difference(const unsigned char a[GLASS_TEST_BYTES],
    const unsigned char b[GLASS_TEST_BYTES])
{
    int maximum=0;
    for(size_t pixel=0;pixel<GLASS_TEST_SIDE*GLASS_TEST_SIDE;++pixel)
        for(size_t channel=0;channel<3U;++channel)
        {
            const int delta=abs((int)a[pixel*4U+channel]-(int)b[pixel*4U+channel]);
            if(delta>maximum) maximum=delta;
        }
    return maximum;
}


#define GLASS_TEST_OK(x) assert((x)==HENKA_SUCCESS)
static henka_engine* glass_test_engine(const char* root)
{
    henka_engine_config c={0};c.application_name="Thin glass cold persistence";c.asset_base_path=".";c.user_data_base_path=root;
    c.window_width=128;c.window_height=128;c.window_start_hidden=true;
    henka_engine* e=NULL;GLASS_TEST_OK(henka_engine_create(&c,&e));
    GLASS_TEST_OK(henka_engine_set_viewport_shading_mode(e,HENKA_VIEWPORT_SHADING_RENDERED));return e;
}
static void glass_test_renderer_values(henka_scene_document_renderer* r,henka_material m)
{
    r->material_override=true;r->material_type=m.type;r->base_color=m.base_color;r->ior=m.ior;r->roughness=m.roughness;
    r->metallic=m.metallic;r->specular_factor=m.specular_factor;r->specular_color=m.specular_color;
    r->alpha_mode=m.alpha_mode;r->double_sided=m.double_sided;r->cast_shadows=m.cast_shadows;r->receive_shadows=m.receive_shadows;
    r->use_lighting=m.use_lighting;r->depth_test=m.depth_test;
}
static henka_scene_document_object glass_test_plane_object(const char* name,henka_material m,float z)
{
    henka_scene_document_object o=henka_scene_document_object_default();
    (void)snprintf(o.name,sizeof(o.name),"%s",name);
    o.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;o.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_PLANE;
    o.source.primitive_dimensions=(henka_vec3){2,1,2};
    o.transform.rotation=henka_quat_from_axis_angle((henka_vec3){1,0,0},1.57079632679f);o.transform.position.z=z;
    glass_test_renderer_values(&o.renderer,m);return o;
}
static void test_thin_glass_persistence(const char* parent)
{
    char root[512],file[768];
    const int root_length=snprintf(root,sizeof(root),"%s/thin-glass-persistence",parent);
    assert(root_length>0 && (size_t)root_length<sizeof(root));
    assert(CREATE_DIRECTORY(root)==0);
    const size_t before=henka_memory_get_allocation_count();
    henka_engine* e=glass_test_engine(root);henka_asset_manager* a=henka_engine_get_asset_manager(e);
    henka_material glass,ordinary;GLASS_TEST_OK(henka_assets_load_builtin_native_material_template(a,HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS,&glass));
    GLASS_TEST_OK(henka_assets_load_builtin_native_material_template(a,HENKA_MATERIAL_TYPE_LIT,&ordinary));
    assert(glass.shader!=ordinary.shader && henka_assets_is_builtin_neutral_thin_glass_shader(a,glass.shader));
    GLASS_TEST_OK(henka_assets_save_native_material_file(a,root,"glass.material",&glass));
    GLASS_TEST_OK(henka_assets_save_native_material_file(a,root,"ordinary.material",&ordinary));
    henka_material_asset* invalid=NULL;
    assert(henka_assets_load_native_material_asset(a,root,"glass.material",&ordinary,&invalid)!=HENKA_SUCCESS && !invalid);
    henka_material_asset* ordinary_asset=NULL;GLASS_TEST_OK(henka_assets_load_native_material_asset(a,root,"ordinary.material",&ordinary,&ordinary_asset));
    henka_material_asset* glass_asset=NULL;GLASS_TEST_OK(henka_assets_load_native_material_asset(a,root,"glass.material",&glass,&glass_asset));
    henka_settings* map=NULL;GLASS_TEST_OK(henka_assets_encode_native_material_settings(a,&glass,&map));
    GLASS_TEST_OK(henka_settings_set_float(map,"part.0.material.roughness",.1f));
    henka_material unchanged=ordinary;
    assert(henka_assets_decode_native_material_settings_in_root(a,root,map,&glass,&unchanged)!=HENKA_SUCCESS && unchanged.shader==ordinary.shader && unchanged.type==ordinary.type);
    henka_settings_destroy(map);
    henka_authoring_mesh* mesh=NULL;
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_desc_default();
    GLASS_TEST_OK(henka_authoring_mesh_create_plane(&desc,2,2,&mesh));
    henka_authoring_material_slot_id slot=0;GLASS_TEST_OK(henka_authoring_mesh_add_material_slot(mesh,"glass.material",&slot));
    henka_authoring_face_id face=0;GLASS_TEST_OK(henka_authoring_mesh_get_face_id_at(mesh,0,&face));
    GLASS_TEST_OK(henka_authoring_mesh_set_face_material_region(mesh,face,17));
    GLASS_TEST_OK(henka_authoring_mesh_set_region_material_slot(mesh,17,slot));
    char section_path[512];assert(snprintf(section_path,sizeof(section_path),"%s/section.hams",root)>0);
    GLASS_TEST_OK(henka_authoring_mesh_save_file(mesh,section_path));henka_authoring_mesh_destroy(mesh);
    henka_scene_document* d=NULL;GLASS_TEST_OK(henka_scene_document_create(&d));
    henka_scene_document_id background_id=0,inline_id=0,file_id=0,section_id=0;
    henka_material back=ordinary;back.type=HENKA_MATERIAL_TYPE_UNLIT;back.use_lighting=false;back.base_color=(henka_vec4){.25f,.5f,.75f,1};back.cast_shadows=false;back.receive_shadows=false;back.double_sided=true;
    henka_scene_document_object o=glass_test_plane_object("Background",back,0);GLASS_TEST_OK(henka_scene_document_add_object(d,&o,&background_id));
    o=glass_test_plane_object("Inline Glass",glass,1);GLASS_TEST_OK(henka_scene_document_add_object(d,&o,&inline_id));
    henka_scene_document_object bad=o;bad.id=inline_id;bad.renderer.roughness=.1f;
    assert(henka_scene_document_set_object(d,&bad)!=HENKA_SUCCESS);
    henka_scene_document_object preserved;GLASS_TEST_OK(henka_scene_document_get_object(d,inline_id,&preserved));assert(preserved.renderer.roughness==glass.roughness);
    o=glass_test_plane_object("File Glass",glass,1);o.renderer.material_override=false;(void)snprintf(o.renderer.material_path,sizeof(o.renderer.material_path),"glass.material");GLASS_TEST_OK(henka_scene_document_add_object(d,&o,&file_id));
    o=glass_test_plane_object("Section Glass",ordinary,1);o.renderer.material_override=false;o.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;(void)snprintf(o.source.path,sizeof(o.source.path),"section.hams");GLASS_TEST_OK(henka_scene_document_add_object(d,&o,&section_id));
    GLASS_TEST_OK(henka_scene_document_save_file(d,root,"glass.hscene"));henka_scene_document_destroy(d);
    /* Real direct Save Project: glass definition is immutable, IOR override is separate. */
    henka_scene* legacy=NULL;GLASS_TEST_OK(henka_scene_create(&legacy));henka_entity le=henka_scene_create_entity_named(legacy,"LegacyGlass");
    mesh=NULL;GLASS_TEST_OK(henka_authoring_mesh_create_box(&desc,1,1,1,&mesh));
    sandbox3d_authoring_object* owner=NULL;GLASS_TEST_OK(sandbox3d_authoring_object_create_from_mesh(e,legacy,le,mesh,8,&owner));
    henka_authoring_mesh_destroy(mesh);
    henka_material_asset* def=NULL;GLASS_TEST_OK(sandbox3d_adopt_scene_editable_material(a,&glass,le,&def));
    henka_material_instance instance;GLASS_TEST_OK(henka_assets_create_material_instance(def,&instance));
    GLASS_TEST_OK(henka_assets_material_instance_set_float(&instance,HENKA_MATERIAL_INSTANCE_IOR,1.65f));
    henka_settings* legacy_metadata=NULL;GLASS_TEST_OK(henka_settings_create(&legacy_metadata));
    GLASS_TEST_OK(sandbox3d_encode_thin_glass_project_material(a,&instance,legacy_metadata));
    char project[512],source[512],legacy_generation[768];assert(snprintf(project,sizeof(project),"%s/legacy.project",root)>0);assert(snprintf(source,sizeof(source),"%s/legacy.hams",root)>0);
    GLASS_TEST_OK(sandbox3d_authoring_object_save_project_with_metadata(owner,project,source,legacy_metadata));henka_settings_destroy(legacy_metadata);
    const char* generation=sandbox3d_authoring_object_get_source_path(owner);
    const size_t source_length=strlen(source);
    assert(generation && !strncmp(generation,source,source_length) && !strncmp(generation+source_length,".g",2U));
    const int generation_length=snprintf(legacy_generation,sizeof(legacy_generation),"%s",generation);
    assert(generation_length>0 && (size_t)generation_length<sizeof(legacy_generation));
    GLASS_TEST_OK(henka_assets_apply_material_instance_to_entity(&instance,legacy,le));
    bool applied=false;sandbox3d_tile tile;henka_settings* runtime_definition=NULL;char runtime_identity[96];
    GLASS_TEST_OK(sandbox3d_capture_scene_material(e,legacy,le,&applied,&tile,&runtime_definition,runtime_identity,sizeof(runtime_identity)));
    assert(!applied && runtime_definition);
    sandbox3d_native_scene_metadata no_extra={0};
    henka_settings* runtime_metadata=NULL;
    GLASS_TEST_OK(sandbox3d_scene_metadata_encode_full(&no_extra.recipe,&no_extra.paint,NULL,runtime_definition,runtime_identity,&runtime_metadata));
    char runtime_hams[512],runtime_meta[512];
    assert(snprintf(runtime_hams,sizeof(runtime_hams),"%s/runtime.hams",root)>0);
    assert(snprintf(runtime_meta,sizeof(runtime_meta),"%s/runtime.metadata",root)>0);
    GLASS_TEST_OK(henka_authoring_mesh_save_file(sandbox3d_authoring_object_get_mesh(owner),runtime_hams));
    GLASS_TEST_OK(henka_settings_save_file(runtime_metadata,runtime_meta));
    henka_settings_destroy(runtime_metadata);henka_settings_destroy(runtime_definition);
    d=NULL;GLASS_TEST_OK(henka_scene_document_create(&d));
    o=glass_test_plane_object("Runtime glass",instance.material,1);
    o.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(o.source.path,sizeof(o.source.path),"runtime.hams");
    (void)snprintf(o.source.native_metadata_path,sizeof(o.source.native_metadata_path),"runtime.metadata");
    (void)snprintf(o.renderer.material_path,sizeof(o.renderer.material_path),"%s",runtime_identity);
    henka_scene_document_id runtime_id=0;GLASS_TEST_OK(henka_scene_document_add_object(d,&o,&runtime_id));
    GLASS_TEST_OK(henka_scene_document_save_file(d,root,"runtime.hscene"));henka_scene_document_destroy(d);
    sandbox3d_authoring_asset_document* asset_doc=NULL;
    GLASS_TEST_OK(sandbox3d_authoring_asset_document_create(e,legacy,"GlassAsset",&asset_doc));
    size_t part_index=SIZE_MAX;
    GLASS_TEST_OK(sandbox3d_authoring_asset_document_adopt_part(asset_doc,owner,SANDBOX3D_AUTHORING_PRIMITIVE_BOX,&part_index));
    GLASS_TEST_OK(sandbox3d_authoring_asset_document_save(asset_doc,root,"glass.asset"));
    sandbox3d_authoring_asset_document_destroy(asset_doc);henka_scene_destroy(legacy);henka_engine_destroy(e);

    // Cold scene materialization including actual inline, file and HAMS section glass.
    e=glass_test_engine(root);a=henka_engine_get_asset_manager(e);
    const henka_material_asset* cold=NULL;assert(henka_assets_get_material_asset_for_path(a,"glass.material",&cold)==HENKA_ERROR_UNKNOWN && !cold);
    henka_scene* scene=NULL;sandbox3d_game_authoring* game=NULL;
    GLASS_TEST_OK(sandbox3d_game_authoring_open_scene_with_engine(root,"glass.hscene",e,&scene,&game));
    henka_entity bg,targets[3];
    GLASS_TEST_OK(sandbox3d_game_authoring_get_entity_for_document_id(game,background_id,&bg));GLASS_TEST_OK(sandbox3d_game_authoring_get_entity_for_document_id(game,inline_id,&targets[0]));GLASS_TEST_OK(sandbox3d_game_authoring_get_entity_for_document_id(game,file_id,&targets[1]));GLASS_TEST_OK(sandbox3d_game_authoring_get_entity_for_document_id(game,section_id,&targets[2]));
    for(size_t i=0;i<2;++i){henka_material actual;GLASS_TEST_OK(henka_scene_get_entity_material(scene,targets[i],&actual));assert(actual.type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS && henka_assets_is_builtin_neutral_thin_glass_shader(a,actual.shader));}
    GLASS_TEST_OK(henka_assets_get_material_asset_for_path(a,"glass.material",&cold));
    henka_mesh* rendered=NULL;GLASS_TEST_OK(henka_scene_get_entity_mesh(scene,targets[2],&rendered));bool found=false;
    for(size_t p=0;p<rendered->part_count;++p)for(size_t s=0;s<rendered->parts[p].draw_section_count;++s)
        if(rendered->parts[p].draw_sections[s].material_slot_id==slot && rendered->parts[p].draw_sections[s].material_asset==cold) found=true;
    assert(found);
    henka_camera camera=henka_camera_create_orthographic(3,1,.1f,100);camera.position=(henka_vec3){0,0,4};assert(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));GLASS_TEST_OK(henka_scene_set_camera(scene,&camera));
    henka_scene_set_ambient_color(scene,(henka_vec3){0,0,0});
    henka_scene_environment_desc env=henka_scene_environment_default();env.sun.enabled=false;env.moon.enabled=false;env.stars.enabled=false;env.intensity=1;
    env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){0,0,0};GLASS_TEST_OK(henka_scene_set_environment(scene,env));
    unsigned char unobstructed[GLASS_TEST_BYTES],renders[3][GLASS_TEST_BYTES];
    for(size_t i=0;i<3;++i)GLASS_TEST_OK(henka_scene_set_entity_visible(scene,targets[i],false));
    assert(glass_test_capture(e->renderer,scene,unobstructed));
    for(size_t i=0;i<3;++i){GLASS_TEST_OK(henka_scene_set_entity_visible(scene,targets[i],true));assert(glass_test_capture(e->renderer,scene,renders[i]));GLASS_TEST_OK(henka_scene_set_entity_visible(scene,targets[i],false));}
    printf("Cold glass render: inline/file max RGB %d, inline/section max RGB %d, pane/unobstructed RGB %d\n",glass_test_max_difference(renders[0],renders[1]),glass_test_max_difference(renders[0],renders[2]),glass_test_max_difference(renders[0],unobstructed));
    assert(glass_test_max_difference(renders[0],renders[1])<=2 && glass_test_max_difference(renders[0],renders[2])<=2 && glass_test_max_difference(renders[0],unobstructed)>2);
    sandbox3d_game_authoring_destroy(game);henka_scene_destroy(scene);henka_engine_destroy(e);
    // Separate cold legacy startup.
    e=glass_test_engine(root);a=henka_engine_get_asset_manager(e);GLASS_TEST_OK(henka_assets_load_builtin_native_material_template(a,HENKA_MATERIAL_TYPE_LIT,&ordinary));
    legacy=NULL;GLASS_TEST_OK(henka_scene_create(&legacy));le=henka_scene_create_entity_named(legacy,"Imported");
    henka_material_asset* imported=NULL;GLASS_TEST_OK(henka_assets_adopt_runtime_material(a,"test/imported.material",&ordinary,&imported));
    GLASS_TEST_OK(henka_scene_apply_material_asset_override(legacy,le,imported,ordinary));
    mesh=NULL;GLASS_TEST_OK(henka_authoring_mesh_create_box(&desc,2,2,2,&mesh));owner=NULL;GLASS_TEST_OK(sandbox3d_authoring_object_create_from_mesh(e,legacy,le,mesh,8,&owner));henka_authoring_mesh_destroy(mesh);
    sandbox3d_material_editor_binding bindings[2]={0},*published=NULL;
    GLASS_TEST_OK(sandbox3d_restore_native_authoring_project(e,legacy,le,owner,project,bindings,2,&published));
    assert(published && published->asset!=imported && published->instance->material.type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS && published->instance->material.ior==1.65f);
    henka_material base;GLASS_TEST_OK(henka_assets_get_material_asset_material(published->asset,&base));assert(base.ior==1.52f && henka_assets_is_builtin_neutral_thin_glass_shader(a,base.shader));
    printf("Legacy v4 exact base IOR %.3f/effective %.3f, native shader v3 retained\n",base.ior,published->instance->material.ior);
    /* Failure after successful publication must retain the previous material
     * definition, instance, source geometry and both revision authorities. */
    const sandbox3d_material_editor_binding* prior_binding=published;
    const henka_material_asset* prior_definition=published->asset;
    const uint64_t prior_geometry=sandbox3d_authoring_object_get_geometry_revision(owner);
    const uint64_t prior_scene=henka_scene_get_render_revision(legacy);
    henka_mesh* prior_mesh=NULL;
    GLASS_TEST_OK(henka_scene_get_entity_mesh(legacy,le,&prior_mesh));
    legacy_metadata=NULL;GLASS_TEST_OK(henka_settings_create(&legacy_metadata));
    GLASS_TEST_OK(henka_settings_load_file(legacy_metadata,project));
    GLASS_TEST_OK(henka_settings_set_float(legacy_metadata,"glass.effective.part.0.material.roughness",.1f));
    GLASS_TEST_OK(henka_settings_save_file(legacy_metadata,project));
    henka_settings_destroy(legacy_metadata);
    published=NULL;
    assert(sandbox3d_restore_native_authoring_project(e,legacy,le,owner,project,bindings,2,&published)!=HENKA_SUCCESS && !published);
    henka_mesh* retained_mesh=NULL;GLASS_TEST_OK(henka_scene_get_entity_mesh(legacy,le,&retained_mesh));
    const henka_material_asset* retained_definition=NULL;GLASS_TEST_OK(henka_scene_get_entity_material_asset(legacy,le,&retained_definition));
    assert(retained_mesh==prior_mesh && retained_definition==prior_definition &&
        prior_binding->asset==prior_definition && prior_binding->instance->material.ior==1.65f &&
        sandbox3d_authoring_object_get_geometry_revision(owner)==prior_geometry &&
        henka_scene_get_render_revision(legacy)==prior_scene);
    puts("Malformed legacy glass material preserves committed geometry/material/instance revisions PASS");
    sandbox3d_authoring_object_destroy(owner);sandbox3d_destroy_material_editor_bindings(bindings,2);henka_scene_destroy(legacy);henka_engine_destroy(e);
    // Separate cold native runtime definition scene, then editable asset file.
    e=glass_test_engine(root);a=henka_engine_get_asset_manager(e);cold=NULL;
    assert(henka_assets_get_material_asset_for_path(a,runtime_identity,&cold)==HENKA_ERROR_UNKNOWN && !cold);
    scene=NULL;game=NULL;GLASS_TEST_OK(sandbox3d_game_authoring_open_scene_with_engine(root,"runtime.hscene",e,&scene,&game));
    henka_entity re;GLASS_TEST_OK(sandbox3d_game_authoring_get_entity_for_document_id(game,runtime_id,&re));
    henka_material effective;GLASS_TEST_OK(henka_scene_get_entity_material(scene,re,&effective));
    GLASS_TEST_OK(henka_assets_get_material_asset_for_path(a,runtime_identity,&cold));
    GLASS_TEST_OK(henka_assets_get_material_asset_material(cold,&base));
    assert(effective.ior==1.65f && base.ior==1.52f && effective.type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS &&
        henka_assets_is_builtin_neutral_thin_glass_shader(a,effective.shader));
    sandbox3d_game_authoring_destroy(game);henka_scene_destroy(scene);henka_engine_destroy(e);
    e=glass_test_engine(root);a=henka_engine_get_asset_manager(e);scene=NULL;asset_doc=NULL;GLASS_TEST_OK(henka_scene_create(&scene));
    GLASS_TEST_OK(henka_assets_load_builtin_native_material_template(a,HENKA_MATERIAL_TYPE_LIT,&ordinary));
    assert(sandbox3d_authoring_asset_document_load(e,scene,root,"glass.asset",8,&ordinary,&asset_doc)!=HENKA_SUCCESS &&
        !asset_doc && henka_scene_get_entity_count(scene)==0);
    GLASS_TEST_OK(sandbox3d_authoring_asset_document_load(e,scene,root,"glass.asset",8,NULL,&asset_doc));
    owner=sandbox3d_authoring_asset_document_get_part(asset_doc,0);assert(owner);
    GLASS_TEST_OK(henka_scene_get_entity_material(scene,sandbox3d_authoring_object_get_entity(owner),&effective));
    assert(effective.type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS && effective.ior==1.65f && henka_assets_is_builtin_neutral_thin_glass_shader(a,effective.shader));
    sandbox3d_authoring_asset_document_destroy(asset_doc);henka_scene_destroy(scene);henka_engine_destroy(e);
    puts("Cold runtime definition base/effective IOR, exact asset template rejection and editable asset reopen PASS");
    assert(remove(legacy_generation)==0);
    const char* files[]={"glass.material","ordinary.material","glass.hscene","section.hams",
        "legacy.project","runtime.hams","runtime.hscene",
        "runtime.metadata","glass.asset","authored_assets/GlassAsset/rev1/LegacyGlass.hams",
        "authored_assets/GlassAsset/rev1/LegacyGlass.material"};
    for(size_t i=0;i<sizeof(files)/sizeof(files[0]);++i)
    {
        const int n=snprintf(file,sizeof(file),"%s/%s",root,files[i]);
        assert(n>0 && (size_t)n<sizeof(file) && remove(file)==0);
    }
    const char* dirs[]={"authored_assets/GlassAsset/rev1","authored_assets/GlassAsset","authored_assets"};
    for(size_t i=0;i<sizeof(dirs)/sizeof(dirs[0]);++i)
    {
        const int n=snprintf(file,sizeof(file),"%s/%s",root,dirs[i]);
        assert(n>0 && (size_t)n<sizeof(file) && REMOVE_DIRECTORY(file)==0);
    }
    assert(REMOVE_DIRECTORY(root)==0);
    assert(henka_memory_get_allocation_count()==before);puts("Thin glass persistence PASS");
}

#undef GLASS_TEST_OK

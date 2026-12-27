#include <henka/henka.h>
#include <henka/authoring_modeling.h>
#include <henka/skin_binding.h>
#include <henka/skeletal_player.h>
#include <henka/skeletal_clip_asset.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

typedef struct run_state {
    henka_scene *authored,*play;
    henka_mesh *rest_render,*runtime_render;
    henka_shader *shader;
    henka_skin_binding *skin;
    henka_skeletal_clip *clip;
    henka_skeletal_player player;
    henka_skeleton_pose pose;
    henka_entity entity;
    size_t frames;
    henka_authoring_vertex_id top;
    henka_vec3 top_rest;
    bool success;
} run_state;

#define REQUIRE(x) do { if (!(x)) {fprintf(stderr,"rig fixture line %d: %s\n",__LINE__,#x); goto cleanup;} } while(0)
static bool make_assets(run_state* s)
{
    bool ok=false;henka_skeleton rig={0};
    henka_authoring_mesh* mesh=NULL;henka_skin_binding* skin=NULL;henka_skeletal_clip* clip=NULL;
    henka_authoring_mesh_desc desc=henka_authoring_mesh_desc_default();
    henka_skeleton_bone root={0},child={0};uint32_t root_id=0,child_id=0;
    snprintf(root.name,sizeof(root.name),"root");root.parent=HENKA_SKELETON_NO_PARENT;
    root.rest=henka_transform_identity();root.length=1;root.rest.position.y=-1;
    snprintf(child.name,sizeof(child.name),"flex");child.parent=0;child.rest=henka_transform_identity();child.rest.position.y=1;child.length=1;
    REQUIRE(henka_skeleton_append(&rig,&root,&root_id)==HENKA_SUCCESS&&root_id==0);
    REQUIRE(henka_skeleton_append(&rig,&child,&child_id)==HENKA_SUCCESS&&child_id==1);
    REQUIRE(henka_authoring_mesh_create_box(&desc,.55f,2,.4f,&mesh)==HENKA_SUCCESS);
    REQUIRE(henka_skin_binding_create(mesh,&rig,2,&skin)==HENKA_SUCCESS);
    for(size_t i=0;i<henka_authoring_mesh_get_counts(mesh).vertices;++i){
        henka_authoring_vertex_id id; REQUIRE(henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,id);REQUIRE(v);
        const henka_skin_influence influence={v->position.y>0?1U:0U,1};
        const henka_skin_weights weights={1,&influence};
        REQUIRE(henka_skin_binding_set_weights(skin,id,&weights)==HENKA_SUCCESS);
        if(v->position.y>0){s->top=id;s->top_rest=v->position;}
    }
    REQUIRE(s->top_rest.y==1);
    REQUIRE(henka_skeletal_clip_create(&rig,1000,&clip)==HENKA_SUCCESS);
    henka_skeletal_key key={1,0,child.rest,HENKA_SKELETAL_LINEAR};
    REQUIRE(henka_skeletal_clip_set_key(clip,&key)==HENKA_SUCCESS);
    key.tick=1000;key.local.rotation=henka_quat_from_axis_angle((henka_vec3){0,0,1},-.7853981634f);
    REQUIRE(henka_skeletal_clip_set_key(clip,&key)==HENKA_SUCCESS);
    REQUIRE(henka_skin_binding_save_file(skin,"fixture.hskn")==HENKA_SUCCESS);
    REQUIRE(henka_skeletal_clip_save_file(clip,"fixture.hclip")==HENKA_SUCCESS);
    REQUIRE(henka_skin_binding_load_file("fixture.hskn",&s->skin)==HENKA_SUCCESS);
    REQUIRE(henka_skeletal_clip_load_file("fixture.hclip",&s->clip)==HENKA_SUCCESS);
    REQUIRE(henka_skeletal_rigs_match(henka_skin_binding_get_skeleton(s->skin),henka_skeletal_clip_get_skeleton(s->clip)));
    ok=true;
cleanup:henka_skeletal_clip_destroy(clip);henka_skin_binding_destroy(skin);henka_authoring_mesh_destroy(mesh);henka_skeleton_destroy(&rig);return ok;
}

static void retire(run_state* s)
{
    henka_scene_destroy(s->play); s->play=NULL;
    henka_scene_destroy(s->authored);s->authored=NULL;
    henka_mesh_destroy(s->runtime_render);s->runtime_render=NULL;
    henka_mesh_destroy(s->rest_render);s->rest_render=NULL;
    /* Shader belongs to the engine asset manager. */ s->shader=NULL;
    henka_skeleton_pose_destroy(&s->pose);
    henka_skeletal_clip_destroy(s->clip);s->clip=NULL;
    henka_skin_binding_destroy(s->skin);s->skin=NULL;
}
static henka_result initialize(henka_engine* e,void* data)
{
    run_state* s=data;henka_material m=henka_material_default();
    henka_camera camera=henka_camera_create_perspective(1.0f,4.0f/3.0f,.1f,100);
    REQUIRE(make_assets(s));
    REQUIRE(henka_scene_create(&s->authored)==HENKA_SUCCESS);
    REQUIRE(henka_mesh_create_from_authoring_mesh(e,henka_skin_binding_get_rest_mesh(s->skin),&s->rest_render)==HENKA_SUCCESS);
    REQUIRE(henka_assets_load_shader(henka_engine_get_asset_manager(e),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&s->shader)==HENKA_SUCCESS);
    REQUIRE((s->entity=henka_scene_create_entity_named(s->authored,"Rigged display"))!=0);
    m.shader=s->shader;m.base_color=(henka_vec4){.2f,.65f,.8f,1};m.roughness=.45f;
    REQUIRE(henka_scene_set_entity_mesh(s->authored,s->entity,s->rest_render)==HENKA_SUCCESS);
    REQUIRE(henka_scene_set_entity_material(s->authored,s->entity,m)==HENKA_SUCCESS);
    REQUIRE(henka_scene_set_entity_local_bounds(s->authored,s->entity,(henka_bounds){{0,0,0},{.275f,1,.2f}})==HENKA_SUCCESS);
    camera.position=(henka_vec3){3,2.5f,5};REQUIRE(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    REQUIRE(henka_scene_set_camera(s->authored,&camera)==HENKA_SUCCESS);
    henka_scene_set_light_direction(s->authored,(henka_vec3){-.4f,-1,-.2f});henka_scene_set_light_intensity(s->authored,3);
    REQUIRE(henka_scene_clone(s->authored,&s->play)==HENKA_SUCCESS);
    REQUIRE(henka_engine_set_scene(e,s->play)==HENKA_SUCCESS);
    REQUIRE(henka_engine_set_viewport_shading_mode(e,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    REQUIRE(henka_skeletal_player_start(&s->player,s->clip,HENKA_SKELETAL_CLAMP,0,true,&s->pose)==HENKA_SUCCESS);
    return HENKA_SUCCESS;
cleanup:retire(s);return HENKA_ERROR_INVALID_STATE;
}
static void update(henka_engine* e,double delta,void* data)
{
    run_state* s=data;henka_authoring_mesh* deformed=NULL;henka_mesh* candidate=NULL,*authored_mesh=NULL;
    (void)delta;
    if(s->frames==0){REQUIRE(henka_engine_request_frame_capture(e,"rest.bmp")==HENKA_SUCCESS);}
    else if(s->frames<=8){
        REQUIRE(henka_skeletal_player_advance(&s->player,125,&s->pose)==HENKA_SUCCESS);
        REQUIRE(henka_skin_binding_evaluate(s->skin,&s->pose,&deformed)==HENKA_SUCCESS);
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(deformed,s->top);
        REQUIRE(v && v->position.x>s->top_rest.x);
        REQUIRE(henka_mesh_create_from_authoring_mesh(e,deformed,&candidate)==HENKA_SUCCESS);
        henka_vec3 lo=v->position,hi=v->position;
        for(size_t i=0;i<henka_authoring_mesh_get_counts(deformed).vertices;++i){
            henka_authoring_vertex_id id;REQUIRE(henka_authoring_mesh_get_vertex_id_at(deformed,i,&id)==HENKA_SUCCESS);
            const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(deformed,id);REQUIRE(a);
            lo.x=fminf(lo.x,a->position.x);lo.y=fminf(lo.y,a->position.y);lo.z=fminf(lo.z,a->position.z);
            hi.x=fmaxf(hi.x,a->position.x);hi.y=fmaxf(hi.y,a->position.y);hi.z=fmaxf(hi.z,a->position.z);
        }
        const henka_bounds bounds={{(lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f},{(hi.x-lo.x)*.5f,(hi.y-lo.y)*.5f,(hi.z-lo.z)*.5f}};
        REQUIRE(henka_scene_set_entity_local_bounds(s->play,s->entity,bounds)==HENKA_SUCCESS);
        REQUIRE(henka_scene_set_entity_mesh(s->play,s->entity,candidate)==HENKA_SUCCESS);
        henka_mesh_destroy(s->runtime_render);s->runtime_render=candidate;candidate=NULL;
        REQUIRE(henka_scene_get_entity_mesh(s->authored,s->entity,&authored_mesh)==HENKA_SUCCESS && authored_mesh==s->rest_render);
        const henka_authoring_vertex* rest=henka_authoring_mesh_get_vertex(henka_skin_binding_get_rest_mesh(s->skin),s->top);
        REQUIRE(rest && rest->position.x==s->top_rest.x && rest->position.y==s->top_rest.y);
        printf("tick=%zu upper=(%.4f,%.4f) source=(%.4f,%.4f)\n",s->frames*125,v->position.x,v->position.y,rest->position.x,rest->position.y);
        if(s->frames==4) REQUIRE(henka_engine_request_frame_capture(e,"mid.bmp")==HENKA_SUCCESS);
        if(s->frames==8) REQUIRE(henka_engine_request_frame_capture(e,"final.bmp")==HENKA_SUCCESS);
    }
    else {
        henka_engine_diagnostics d;
        REQUIRE(henka_engine_get_diagnostics(e,&d)==HENKA_SUCCESS && d.rendered_scene_visible_entities>0 && d.rendered_scene_draw_calls>0);
        REQUIRE(!s->player.playing);
        s->success=true;henka_engine_request_exit(e);
    }
    ++s->frames;henka_authoring_mesh_destroy(deformed);return;
cleanup:henka_authoring_mesh_destroy(deformed);henka_mesh_destroy(candidate);henka_engine_request_exit(e);
}
static void shutdown_run(henka_engine* e,void* data){(void)e;retire(data);}
int external_native_rig_render_workflow(void)
{
    /* Test-only output must be confined to a fresh runner-owned fixture. */
    FILE* receipt=NULL;
#if defined(_MSC_VER)
    if(fopen_s(&receipt,"henka-rig-fixture.owner","rb")!=0) return 1;
#else
    receipt=fopen("henka-rig-fixture.owner","rb");
    if(!receipt) return 1;
#endif
    char token[32]={0};
    size_t read=fread(token,1,sizeof(token)-1,receipt);
    fclose(receipt);
    if(read!=strlen("HENKA-RIG-FIXTURE-1")||strcmp(token,"HENKA-RIG-FIXTURE-1")!=0) return 1;
    const char* outputs[]={"fixture.hskn","fixture.hclip","rest.bmp","mid.bmp","final.bmp"};
    for(size_t i=0;i<sizeof(outputs)/sizeof(outputs[0]);++i){
        FILE* prior=NULL;
#if defined(_MSC_VER)
        (void)fopen_s(&prior,outputs[i],"rb");
#else
        prior=fopen(outputs[i],"rb");
#endif
        if(prior){fclose(prior);return 1;}
    }
    run_state s={0};henka_engine* e=NULL;henka_engine_config config={0};size_t baseline=henka_memory_get_allocation_count();
    config.application_name="Native rig public runtime probe";config.window_width=640;config.window_height=480;
    config.user_data_base_path="rig-user"; config.package_mode=HENKA_PACKAGE_MODE_DEVELOPMENT;
    config.on_initialize=initialize;config.on_update=update;config.on_shutdown=shutdown_run;config.user_data=&s;
    henka_result r=henka_engine_create(&config,&e);if(r==HENKA_SUCCESS)r=henka_engine_run(e);
    henka_engine_destroy(e);
    if(r!=HENKA_SUCCESS||!s.success||henka_memory_get_allocation_count()!=baseline)return 1;
    puts("NATIVE RIG SCENE CLONE RENDER PASS");return 0;
}

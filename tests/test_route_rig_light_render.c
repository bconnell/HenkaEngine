/* Fixed external observer proves actual native light footprint moves on the
 * road as the shared visual rig path advances; camera look is independent. */
#include "../examples/sandbox3d/project_route_travel.h"
#include "../engine/src/henka_internal.h"
#include <henka/core.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/mesh.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>

#define CHECK(v) do {if(!(v)){fprintf(stderr,"rig light render line %d: %s\n",__LINE__,#v);goto cleanup;}}while(0)
static unsigned u32(const unsigned char* p)
{
    return (unsigned)p[0]|((unsigned)p[1]<<8)|((unsigned)p[2]<<16)|((unsigned)p[3]<<24);
}
static FILE* read_file(const char* name)
{
    FILE* f=NULL;
#if defined(_WIN32)
    if(fopen_s(&f,name,"rb")!=0)return NULL;
#else
    f=fopen(name,"rb");
#endif
    return f;
}
static bool absent(const char* name)
{
    FILE* f=read_file(name);
    if(!f)return errno==ENOENT;
    fclose(f);return false;
}
static bool footprint_pixel(const char* path,henka_vec2 point,unsigned* value)
{
    FILE* f=read_file(path);
    if(!f)return false;
    unsigned char header[54];
    bool ok=fread(header,1U,sizeof(header),f)==sizeof(header) && header[0]=='B' && header[1]=='M' &&
        u32(header+18)==320U && (u32(header+22)==240U || u32(header+22)==UINT32_C(4294967056)) &&
        header[28]==24U;
    const int x=(int)point.x,y=(int)point.y;
    if(x<2 || x>=318 || y<2 || y>=238)ok=false;
    unsigned sum=0U;
    for(int dy=-2;ok && dy<=2;++dy)
    {
        const uint32_t row=(uint32_t)(u32(header+22)==240U?239-(y+dy):y+dy);
        unsigned char pixels[15];
        ok=fseek(f,(long)(u32(header+10)+row*960U+(unsigned)(x-2)*3U),SEEK_SET)==0 &&
            fread(pixels,1U,sizeof(pixels),f)==sizeof(pixels);
        if(ok)for(size_t i=0U;i<sizeof(pixels);++i)sum+=pixels[i];
    }
    fclose(f);if(ok)*value=sum/75U;return ok;
}
static bool field(sandbox3d_route_travel* d,const char* key,const char* value)
{
    bool handled=false;
    return sandbox3d_route_travel_field(d,key,value,&handled)==HENKA_SUCCESS && handled;
}
int main(int argc,char** argv)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const char* captures[]={"rig-light-start.bmp","rig-light-mid.bmp","rig-light-end.bmp","rig-light-restored.bmp"};
    if(argc!=1 && argc!=5)return 1;
    if(argc==5)for(size_t i=0U;i<4U;++i)captures[i]=argv[i+1U];
    bool ok=false,frame=false,owned[4]={false};
    henka_engine* engine=NULL;henka_scene* scene=NULL;henka_mesh* mesh=NULL;henka_shader* shader=NULL;
    henka_camera_path* path=NULL;sandbox3d_route_visual_rig* rig=NULL;
    sandbox3d_route_travel declaration={0};
    henka_engine_config config={0};config.application_name="Native moving spotlight footprint";
    config.window_width=320;config.window_height=240;config.asset_base_path=".";config.window_start_hidden=true;
    for(size_t i=0U;i<4U;++i)CHECK(absent(captures[i]));
    CHECK(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    CHECK(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)==HENKA_SUCCESS);
    CHECK(henka_mesh_create_cube(engine,&mesh)==HENKA_SUCCESS);
    henka_scene_render_settings lighting=henka_scene_render_settings_default();
    lighting.light_intensity=0.0f;lighting.ambient_color=(henka_vec3){0.025f,0.025f,0.025f};
    CHECK(henka_scene_set_render_settings(scene,lighting)==HENKA_SUCCESS);
    henka_camera observer=henka_camera_create_orthographic(12.0f,4.0f/3.0f,0.1f,100.0f);
    observer.position=(henka_vec3){0,12,8};
    CHECK(henka_camera_look_at(&observer,(henka_vec3){0,0,0}));
    CHECK(henka_scene_set_camera(scene,&observer)==HENKA_SUCCESS);
    henka_entity road=henka_scene_create_entity_named(scene,"Static road");
    henka_entity root=henka_scene_create_entity_named(scene,"Native lamp carrier");
    henka_entity cabin=henka_scene_create_entity_named(scene,"Native carrier mesh");
    CHECK(road!=HENKA_INVALID_ENTITY && root!=HENKA_INVALID_ENTITY && cabin!=HENKA_INVALID_ENTITY);
    henka_transform t=henka_transform_identity();t.position.y=-0.2f;t.scale=(henka_vec3){14.0f,0.4f,9.0f};
    henka_material material=henka_material_default();material.shader=shader;
    material.base_color=(henka_vec4){0.5f,0.5f,0.5f,1};material.use_lighting=true;
    material.cast_shadows=false;material.receive_shadows=false;
    CHECK(henka_scene_set_entity_transform(scene,road,t)==HENKA_SUCCESS &&
        henka_scene_set_entity_mesh(scene,road,mesh)==HENKA_SUCCESS &&
        henka_scene_set_entity_material(scene,road,material)==HENKA_SUCCESS);
    t=henka_transform_identity();t.position.x=-4.0f;
    CHECK(henka_scene_set_entity_transform(scene,root,t)==HENKA_SUCCESS);
    t=henka_transform_identity();t.position=(henka_vec3){0,0.4f,0.6f};t.scale=(henka_vec3){0.45f,0.3f,0.5f};
    CHECK(henka_scene_set_entity_transform(scene,cabin,t)==HENKA_SUCCESS &&
        henka_scene_set_entity_mesh(scene,cabin,mesh)==HENKA_SUCCESS &&
        henka_scene_set_entity_local_bounds(scene,cabin,(henka_bounds){{-0.5f,-0.5f,-0.5f},{0.5f,0.5f,0.5f}})==HENKA_SUCCESS &&
        henka_scene_set_entity_material(scene,cabin,material)==HENKA_SUCCESS &&
        henka_scene_set_entity_parent(scene,cabin,root,HENKA_SCENE_PARENT_KEEP_LOCAL)==HENKA_SUCCESS);
    henka_scene_light_desc original[2]={{0}};
    for(uint32_t i=0U;i<2U;++i)
    {
        uint32_t slot=UINT32_MAX;
        henka_scene_light_desc light={HENKA_SCENE_LIGHT_SPOT,{-4.0f+(i?0.35f:-0.35f),1.6f,-0.5f},
            {0,-1,-0.5f},{1,0.92f,0.8f},18.0f,6.0f,0.96f,0.85f,true, {0}};
        CHECK(henka_scene_add_light(scene,light,&slot)==HENKA_SUCCESS && slot==i);
        CHECK(henka_scene_get_light(scene,slot,&original[i])==HENKA_SUCCESS);
    }
    CHECK(field(&declaration,"travel.rig.root","1") &&
        field(&declaration,"travel.rig.offset","0,2,0") &&
        field(&declaration,"travel.rig.heading.0","0") &&
        field(&declaration,"travel.rig.heading.1","0.7") &&
        field(&declaration,"travel.rig.light.0","-0.35,1.6,-0.5,0,-1,-0.5") &&
        field(&declaration,"travel.rig.light.1","0.35,1.6,-0.5,0,-1,-0.5") &&
        field(&declaration,"travel.key.0","0,-4,2,0,0.2,0,0,linear") &&
        field(&declaration,"travel.key.1","4,4,2,0,0.2,0,0,linear"));
    CHECK(sandbox3d_route_travel_compile(&declaration,&path)==HENKA_SUCCESS);
    henka_camera seat=henka_camera_create_perspective(1.0f,4.0f/3.0f,0.1f,100.0f);
    CHECK(henka_camera_path_sample(path,0,&seat)==HENKA_SUCCESS);
    const henka_result begin=sandbox3d_route_visual_rig_begin(&declaration,scene,root,&seat,&rig);
    if(begin!=HENKA_SUCCESS)fprintf(stderr,"rig begin: %s\n",henka_result_to_string(begin));
    CHECK(begin==HENKA_SUCCESS);
    CHECK(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    henka_vec2 pixels[3]={{0}};
    for(size_t i=0U;i<3U;++i)
    {
        const float heading=(float)i*0.35f;
        const henka_vec3 target=henka_vec3_add((henka_vec3){-4.0f+(float)i*4.0f,0,0},
            henka_quat_rotate_vec3(henka_quat_from_axis_angle((henka_vec3){0,1,0},heading),(henka_vec3){0,0,-1.3f}));
        CHECK(henka_camera_world_to_screen(&observer,320,240,target,&pixels[i],NULL)==HENKA_SUCCESS);
    }
    unsigned luminance[4][3]={{0}};
    for(size_t i=0U;i<4U;++i)
    {
        if(i<3U)
        {
            CHECK(henka_camera_path_sample(path,(double)i*2.0,&seat)==HENKA_SUCCESS);
            CHECK(sandbox3d_route_visual_rig_apply(rig,&seat,(double)i*2.0)==HENKA_SUCCESS);
        }
        else CHECK(sandbox3d_route_visual_rig_restore(rig)==HENKA_SUCCESS);
        for(size_t j=0U;j<2U;++j)
        {
            if(j==1U){CHECK(henka_engine_request_frame_capture(engine,captures[i])==HENKA_SUCCESS);owned[i]=true;}
            CHECK(henka_renderer_begin_frame(engine->renderer)==HENKA_SUCCESS);
            frame=true;henka_renderer_clear_frame(engine->renderer);
            CHECK(henka_renderer_draw_scene(engine->renderer,scene)==HENKA_SUCCESS);
            CHECK(henka_renderer_end_frame(engine->renderer)==HENKA_SUCCESS);frame=false;
        }
        henka_engine_diagnostics diagnostics={0};
        CHECK(henka_engine_get_diagnostics(engine,&diagnostics)==HENKA_SUCCESS &&
            diagnostics.rendered_scene_draw_calls>=2U && diagnostics.rendered_scene_budget_dropped_entities==0U);
        for(size_t j=0U;j<3U;++j)CHECK(footprint_pixel(captures[i],pixels[j],&luminance[i][j]));
        printf("native rig light frame %zu fixed-road luminance %u,%u,%u\n",i,luminance[i][0],luminance[i][1],luminance[i][2]);
        const size_t active=i==3U?0U:i;
        for(size_t j=0U;j<3U;++j)if(j!=active)CHECK(luminance[i][active]>luminance[i][j]+20U);
    }
    CHECK(luminance[0][0]==luminance[3][0] && luminance[0][1]==luminance[3][1] &&
        luminance[0][2]==luminance[3][2] && henka_scene_get_light_count(scene)==2U);
    ok=true;
cleanup:
    if(frame)(void)henka_renderer_end_frame(engine->renderer);
    sandbox3d_route_visual_rig_destroy(rig);
    sandbox3d_route_travel_dispose(&declaration);
    henka_camera_path_destroy(path);henka_scene_destroy(scene);henka_mesh_destroy(mesh);henka_engine_destroy(engine);
    if(argc==1)for(size_t i=0U;i<4U;++i)if(owned[i])(void)remove(captures[i]);
    if(henka_memory_get_allocation_count()!=baseline)ok=false;
    if(ok)puts("native cinematic rig spotlight footprint PASS");
    return ok?0:1;
}

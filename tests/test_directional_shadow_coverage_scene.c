/* Real native shadow maps. A fixed near-outside/far-inside foreground
 * receiver must not lose occlusion merely because of camera depth. */
#include <henka/engine.h>
#include <henka/memory.h>
#include "henka_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define MAKE_DIR(p) _mkdir(p)
#define REMOVE_DIR(p) _rmdir(p)
#define PROCESS_ID() _getpid()
#else
#include <sys/stat.h>
#include <unistd.h>
#define MAKE_DIR(p) mkdir(p,0700)
#define REMOVE_DIR(p) rmdir(p)
#define PROCESS_ID() getpid()
#endif
#define CHECK(x) do{if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);goto cleanup;}}while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
enum { WIDTH=320, HEIGHT=240, ROW=WIDTH*3, HEADER=54 };
static unsigned char* read_frame(const char* path)
{
    FILE* file=NULL;
#if defined(_WIN32)
    if(fopen_s(&file,path,"rb")!=0)return NULL;
#else
    file=fopen(path,"rb");
#endif
    if(!file)return NULL;
    unsigned char header[HEADER],*data=NULL;
    if(fread(header,1U,HEADER,file)==HEADER&&header[0]=='B'&&header[1]=='M'&&header[10]==HEADER&&
        header[18]==(WIDTH&255)&&header[19]==(WIDTH>>8)&&header[22]==(256-HEIGHT)&&
        header[23]==255&&header[24]==255&&header[25]==255&&header[28]==24)
    {
        data=malloc((size_t)ROW*HEIGHT);
        if(data&&(fread(data,1U,(size_t)ROW*HEIGHT,file)!=(size_t)ROW*HEIGHT||fgetc(file)!=EOF))
        {free(data);data=NULL;}
    }
    fclose(file);return data;
}
static henka_result add_box(henka_scene* scene,henka_mesh* mesh,henka_shader* shader,
    const char* name,henka_vec3 position,henka_vec3 size,bool cast)
{
    henka_entity entity=henka_scene_create_entity_named(scene,name);
    if(entity==HENKA_INVALID_ENTITY)return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result r=henka_scene_set_entity_mesh(scene,entity,mesh);
    henka_transform transform=henka_transform_identity();
    transform.position=position;transform.scale=size;
    if(r==HENKA_SUCCESS)r=henka_scene_set_entity_transform(scene,entity,transform);
    henka_material material=henka_material_default();
    material.shader=shader;material.base_color=(henka_vec4){.46f,.46f,.46f,1};
    material.roughness=.96f;material.metallic=0.f;
    material.cast_shadows=cast;material.receive_shadows=true;
    if(r==HENKA_SUCCESS)r=henka_scene_set_entity_material(scene,entity,material);
    return r;
}
static bool capture(henka_engine* engine,henka_scene* scene,henka_mesh* mesh,henka_shader* shader,
    const henka_camera* camera,bool cast,const char* path)
{
    bool success=false;
    OK(henka_scene_set_camera(scene,camera));
    henka_scene_environment_desc env=henka_scene_environment_default();
    env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;
    env.sun.enabled=false;env.moon.enabled=false;env.stars.enabled=false;
    env.intensity=0.f;
    OK(henka_scene_set_environment(scene,env));
    henka_scene_set_light_direction(scene,(henka_vec3){.6f,-1.f,0});
    henka_scene_set_light_intensity(scene,2.5f);
    henka_scene_set_light_color(scene,(henka_vec3){1,1,1});
    henka_scene_set_ambient_color(scene,(henka_vec3){.10f,.10f,.10f});
    OK(add_box(scene,mesh,shader,"Ground",(henka_vec3){0,-.05f,-22.f},(henka_vec3){50.f,.1f,60.f},false));
    OK(add_box(scene,mesh,shader,"Near-frustum-excluded caster",(henka_vec3){0,.9f,-1.2f},(henka_vec3){1.2f,1.2f,1.2f},cast));
    OK(add_box(scene,mesh,shader,"Far-cascade positive control",(henka_vec3){0,2.5f,-26.f},(henka_vec3){3.f,3.f,3.f},cast));
    OK(henka_engine_set_scene_viewport(engine,(henka_viewport){0,0,WIDTH-1,HEIGHT}));
    OK(henka_engine_set_scene_viewport(engine,(henka_viewport){0,0,WIDTH,HEIGHT}));
    henka_engine_diagnostics before={0},after={0};
    OK(henka_engine_get_diagnostics(engine,&before));
    CHECK(!before.rendered_temporal_history_valid);
    OK(henka_engine_request_frame_capture(engine,path));
    OK(henka_renderer_begin_frame(engine->renderer));
    henka_renderer_clear_frame(engine->renderer);
    OK(henka_renderer_draw_scene(engine->renderer,scene));OK(henka_renderer_end_frame(engine->renderer));
    OK(henka_engine_get_diagnostics(engine,&after));
    CHECK(after.rendered_shadow_framebuffer_complete&&after.rendered_cascade_shadow_framebuffer_complete&&
        after.rendered_temporal_resolve_count==before.rendered_temporal_resolve_count&&after.rendered_scene_budget_dropped_entities==0U);
    printf("Shadow fixture casting=%d scene CPU %.3f ms GPU %.3f ms\n",cast?1:0,
        after.rendered_scene_cpu_time_milliseconds,after.rendered_scene_gpu_time_milliseconds);
    success=true;
cleanup:return success;
}

static double patch_difference(const unsigned char* off,const unsigned char* on,
    const henka_camera* camera,henka_vec3 world)
{
    henka_vec2 screen;float depth;
    if(henka_camera_world_to_screen(camera,WIDTH,HEIGHT,world,&screen,&depth)!=HENKA_SUCCESS)return -1000.0;
    const int x=(int)floorf(screen.x),y=(int)floorf(screen.y);
    if(x<2||x>=WIDTH-2||y<2||y>=HEIGHT-2)return -1000.0;
    int dark=0;
    for(int dy=-2;dy<=2;++dy)for(int dx=-2;dx<=2;++dx)
    {
        const size_t i=(size_t)(y+dy)*ROW+(size_t)(x+dx)*3U;
        dark+=(int)off[i]-(int)on[i]+(int)off[i+1U]-(int)on[i+1U]+(int)off[i+2U]-(int)on[i+2U];
    }
    const double mean=(double)dark/75.0;
    printf("Receiver world=(%.2f %.2f %.2f) projected=(%d,%d) mean shadow contrast %.3f RGB levels\n",
        (double)world.x,(double)world.y,(double)world.z,x,y,mean);
    return mean;
}

int main(int argc,char** argv)
{
    int rc=1,n;bool own_dir=false;
    char directory[128],off_path[4096]={0},on_path[4096]={0};
    henka_engine* engine=NULL;henka_scene* scenes[2]={NULL,NULL};henka_mesh* mesh=NULL;henka_shader* shader=NULL;
    unsigned char* off=NULL;unsigned char* on=NULL;
    if(argc!=1&&argc!=3)return 2;
    const char* assets=argc==3?argv[1]:".";
    const char* out=argc==3?argv[2]:directory;
    if(argc==1)
    {
        n=snprintf(directory,sizeof(directory),"directional-coverage-%lu",(unsigned long)PROCESS_ID());
        CHECK(n>0&&(size_t)n<sizeof(directory)&&MAKE_DIR(directory)==0);own_dir=true;
    }
    n=snprintf(off_path,sizeof(off_path),"%s/casters-off.bmp",out);CHECK(n>0&&(size_t)n<sizeof(off_path));
    n=snprintf(on_path,sizeof(on_path),"%s/casters-on.bmp",out);CHECK(n>0&&(size_t)n<sizeof(on_path));
    henka_engine_config config={0};config.application_name="Directional coverage native";
    config.asset_base_path=assets;config.user_data_base_path=out;config.window_width=WIDTH;config.window_height=HEIGHT;config.window_start_hidden=true;
    OK(henka_engine_create(&config,&engine));
    OK(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED));
    OK(henka_mesh_create_cube(engine,&mesh));
    OK(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader));
    henka_camera camera=henka_camera_create_perspective(1.1f,4.f/3.f,.1f,100.f);
    camera.position=(henka_vec3){0,2,2};CHECK(henka_camera_look_at(&camera,(henka_vec3){0,0,-8}));
    const float target_z=camera.position.z+18.f*henka_camera_get_forward(&camera).z;
    CHECK(fabsf(-1.2f-target_z)>12.f&&fabsf(-1.2f-target_z)<72.f&&fabsf(-26.f-target_z)<72.f);
    OK(henka_scene_create(&scenes[0]));OK(henka_scene_create(&scenes[1]));
    CHECK(capture(engine,scenes[0],mesh,shader,&camera,false,off_path));
    CHECK(capture(engine,scenes[1],mesh,shader,&camera,true,on_path));
    off=read_frame(off_path);on=read_frame(on_path);CHECK(off&&on);
    const double foreground=patch_difference(off,on,&camera,(henka_vec3){.9f,0,-1.2f});
    const double far=patch_difference(off,on,&camera,(henka_vec3){2.2f,0,-26.f});
    CHECK(foreground>8.0&&far>8.0);
    rc=0;
cleanup:
    free(off);free(on);henka_scene_destroy(scenes[0]);henka_scene_destroy(scenes[1]);
    henka_mesh_destroy(mesh);henka_engine_destroy(engine);
    if(henka_memory_get_allocation_count()!=0U)rc=1;
    if(own_dir&&rc==0){if(remove(off_path)!=0||remove(on_path)!=0||REMOVE_DIR(directory)!=0)rc=1;}
    return rc;
}

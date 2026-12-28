#include <henka/camera_path.h>
#include <henka/core.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/mesh.h>
#include "../engine/src/henka_internal.h"
#include <stdio.h>
#include <errno.h>

#define VERIFY(v) do {if (!(v)) {fprintf(stderr,"camera path render regression %d: %s\n",__LINE__,#v);goto cleanup;}} while(0)
static unsigned get_u32(const unsigned char* p)
{
    return (unsigned)p[0]|((unsigned)p[1]<<8)|((unsigned)p[2]<<16)|((unsigned)p[3]<<24);
}
static bool path_absent(const char* name)
{
    FILE* f=NULL;
#if defined(_WIN32)
    const errno_t err=fopen_s(&f,name,"rb");
    if(err!=0)return err==ENOENT;
#else
    f=fopen(name,"rb");
    if(!f)return errno==ENOENT;
#endif
    fclose(f);return false;
}
static bool center_pixel(const char* name, unsigned char rgb[3])
{
    FILE* f=NULL;
#if defined(_WIN32)
    if(fopen_s(&f,name,"rb")!=0)return false;
#else
    f=fopen(name,"rb");
#endif
    if(!f)return false;
    unsigned char h[54],bgr[3];
    bool ok=fread(h,1,sizeof(h),f)==sizeof(h)&&h[0]=='B'&&h[1]=='M'&&get_u32(h+18)==320&&
        (get_u32(h+22)==240||get_u32(h+22)==UINT32_C(4294967056))&&h[28]==24;
    if(ok)ok=fseek(f,(long)(get_u32(h+10)+(get_u32(h+22)==240?119U:120U)*960U+160U*3U),SEEK_SET)==0&&fread(bgr,1,3,f)==3;
    if(ok){rgb[0]=bgr[2];rgb[1]=bgr[1];rgb[2]=bgr[0];}
    fclose(f);
    return ok;
}

int main(int argc,char** argv)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const char* capture[]={"path-start.bmp","path-mid.bmp","path-end.bmp"};
    if(argc!=1&&argc!=4)return 1;
    if(argc==4)for(size_t i=0;i<3;++i)capture[i]=argv[i+1];
    bool ok=false,frame=false;
    bool owned[3]={false,false,false};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_mesh* mesh=NULL;
    henka_shader* shader=NULL;
    henka_camera_path* path=NULL;
    henka_camera_path_player* player=NULL;
    henka_engine_config config={0};
    config.application_name="Native Camera Path Witness";config.window_width=320;config.window_height=240;config.asset_base_path=".";
    const henka_camera_path_key keys[]={
      {0,{-2,0,4},-HENKA_PI/2,0,0,HENKA_CAMERA_PATH_LINEAR},
      {4,{2,0,4},-HENKA_PI/2,0,0,HENKA_CAMERA_PATH_LINEAR}};
    henka_camera camera=henka_camera_create_perspective(60*HENKA_DEG_TO_RAD,4.0f/3.0f,.1f,100);
    henka_entity e[3]={0};
    const henka_vec4 colors[]={{1,0,0,1},{0,1,0,1},{0,0,1,1}};
    for(size_t i=0;i<3;++i)VERIFY(path_absent(capture[i]));
    VERIFY(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    VERIFY(henka_scene_create(&scene)==HENKA_SUCCESS);
    VERIFY(henka_assets_load_shader(henka_engine_get_asset_manager(engine),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)==HENKA_SUCCESS);
    VERIFY(henka_mesh_create_cube(engine,&mesh)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_create(keys,2,&path)==HENKA_SUCCESS);
    for(size_t i=0;i<3;++i)
    {
        e[i]=henka_scene_create_entity_named(scene,"Static camera witness");
        VERIFY(e[i]!=HENKA_INVALID_ENTITY);
        henka_transform t=henka_transform_identity();
        t.position.x=(float)i*2.0f-2.0f;
        henka_material m=henka_material_default();
        m.shader=shader;m.base_color=colors[i];m.use_lighting=false;m.cast_shadows=false;m.receive_shadows=false;
        VERIFY(henka_scene_set_entity_transform(scene,e[i],t)==HENKA_SUCCESS);
        VERIFY(henka_scene_set_entity_mesh(scene,e[i],mesh)==HENKA_SUCCESS);
        VERIFY(henka_scene_set_entity_material(scene,e[i],m)==HENKA_SUCCESS);
    }
    VERIFY(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_begin(path,scene,&player)==HENKA_SUCCESS);
    for(size_t i=0;i<3;++i)
    {
        if(i>0)VERIFY(henka_camera_path_player_advance(player,2)==HENKA_SUCCESS);
        for(size_t j=0;j<2;++j)
        {
            if(j==1)
            {
                VERIFY(henka_engine_request_frame_capture(engine,capture[i])==HENKA_SUCCESS);
                owned[i]=true;
            }
            VERIFY(henka_renderer_begin_frame(engine->renderer)==HENKA_SUCCESS);
            frame=true;henka_renderer_clear_frame(engine->renderer);
            VERIFY(henka_renderer_draw_scene(engine->renderer,scene)==HENKA_SUCCESS);
            VERIFY(henka_renderer_end_frame(engine->renderer)==HENKA_SUCCESS);frame=false;
        }
        unsigned char rgb[3];
        VERIFY(center_pixel(capture[i],rgb));
        printf("time=%zu center RGB=%u,%u,%u\n",i*2,(unsigned)rgb[0],(unsigned)rgb[1],(unsigned)rgb[2]);
        VERIFY(rgb[i]>80&&rgb[i]>rgb[(i+1)%3]+30&&rgb[i]>rgb[(i+2)%3]+30);
    }
    for(size_t i=0;i<3;++i)
    {
        henka_transform t;
        VERIFY(henka_scene_get_entity_transform(scene,e[i],&t)==HENKA_SUCCESS&&t.position.x==(float)i*2.0f-2.0f);
    }
    VERIFY(henka_camera_path_player_commit(player)==HENKA_SUCCESS);
    ok=true;
cleanup:
    if(frame)(void)henka_renderer_end_frame(engine->renderer);
    if(player){(void)henka_camera_path_player_abandon(player);(void)henka_camera_path_player_destroy(player);}
    henka_camera_path_destroy(path);
    henka_scene_destroy(scene);
    henka_mesh_destroy(mesh);
    henka_engine_destroy(engine);
    if(argc==1)for(size_t i=0;i<3;++i)if(owned[i])(void)remove(capture[i]);
    if(henka_memory_get_allocation_count()!=baseline)ok=false;
    if(ok)puts("camera path native rendered PASS");
    return ok?0:1;
}

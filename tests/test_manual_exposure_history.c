/* Native LDR presentation history belongs to the exposure used to form it.
 * An explicit manual EV change must not average the previous EV's pixels. */
#include <henka/engine.h>
#include <henka/memory.h>
#include "henka_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
enum { W=192,H=144,ROW=W*3,HEADER=54 };
static bool render(henka_engine* e,henka_scene* scene,const char* path)
{
    if(path&&henka_engine_request_frame_capture(e,path)!=HENKA_SUCCESS)return false;
    if(henka_renderer_begin_frame(e->renderer)!=HENKA_SUCCESS)return false;
    henka_renderer_clear_frame(e->renderer);
    if(henka_renderer_draw_scene(e->renderer,scene)!=HENKA_SUCCESS)
    { (void)henka_renderer_abort_frame(e->renderer);return false; }
    return henka_renderer_end_frame(e->renderer)==HENKA_SUCCESS;
}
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
        header[18]==W&&header[19]==0&&header[22]==(256-H)&&header[23]==255&&header[24]==255&&header[25]==255&&header[28]==24)
    {
        data=malloc((size_t)ROW*H);
        if(data&&(fread(data,1U,(size_t)ROW*H,file)!=(size_t)ROW*H||fgetc(file)!=EOF))
        {free(data);data=NULL;}
    }
    fclose(file);return data;
}
static double patch_difference(const unsigned char* a,const unsigned char* b,int* maximum)
{
    double difference=0.0;*maximum=0;
    for(int y=H/2-16;y<H/2+16;++y)for(int x=W/2-16;x<W/2+16;++x)
    {
        size_t i=((size_t)y*W+(size_t)x)*3U;
        for(size_t c=0;c<3U;++c)
        {
            const int delta=(int)b[i+c]-(int)a[i+c];
            difference+=delta;const int magnitude=abs(delta);if(magnitude>*maximum)*maximum=magnitude;
        }
    }
    return difference/(32.0*32.0*3.0);
}
static henka_result scene_box(henka_scene* scene,henka_mesh* cube,henka_shader* shader,
    henka_vec3 position,henka_vec3 scale,henka_vec4 color)
{
    henka_entity entity=henka_scene_create_entity_named(scene,"Exposure specimen");
    if(entity==HENKA_INVALID_ENTITY)return HENKA_ERROR_OUT_OF_MEMORY;
    henka_transform transform=henka_transform_identity();transform.position=position;transform.scale=scale;
    henka_material material=henka_material_default();material.type=HENKA_MATERIAL_TYPE_UNLIT;
    material.shader=shader;material.base_color=color;material.use_lighting=false;
    material.cast_shadows=false;material.receive_shadows=false;
    henka_result r=henka_scene_set_entity_mesh(scene,entity,cube);
    if(r==HENKA_SUCCESS)r=henka_scene_set_entity_transform(scene,entity,transform);
    if(r==HENKA_SUCCESS)r=henka_scene_set_entity_material(scene,entity,material);
    return r;
}
int main(int argc,char**argv)
{
    int rc=1,n;bool own_dir=false;
    char directory[128],old_path[4096]={0},changed_path[4096]={0},fresh_path[4096]={0};
    henka_engine* engine=NULL;henka_scene* scene=NULL;henka_mesh* cube=NULL;henka_shader* shader=NULL;
    unsigned char *old=NULL,*changed=NULL,*fresh=NULL;
    if(argc!=1&&argc!=3)return 2;
    const char* assets=argc==3?argv[1]:".";
    const char* out=argc==3?argv[2]:directory;
    if(argc==1)
    {
        n=snprintf(directory,sizeof(directory),"manual-exposure-%lu",(unsigned long)PROCESS_ID());
        CHECK(n>0&&(size_t)n<sizeof(directory)&&MAKE_DIR(directory)==0);own_dir=true;
    }
    n=snprintf(old_path,sizeof(old_path),"%s/old-ev.bmp",out);CHECK(n>0&&(size_t)n<sizeof(old_path));
    n=snprintf(changed_path,sizeof(changed_path),"%s/changed-ev.bmp",out);CHECK(n>0&&(size_t)n<sizeof(changed_path));
    n=snprintf(fresh_path,sizeof(fresh_path),"%s/fresh-ev.bmp",out);CHECK(n>0&&(size_t)n<sizeof(fresh_path));
    henka_engine_config config={0};config.application_name="Manual exposure history";
    config.asset_base_path=assets;config.user_data_base_path=out;
    config.window_width=W;config.window_height=H;config.window_start_hidden=true;
    OK(henka_engine_create(&config,&engine));OK(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED));
    OK(henka_scene_create(&scene));OK(henka_engine_set_scene(engine,scene));OK(henka_mesh_create_cube(engine,&cube));
    OK(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader));
    henka_scene_environment_desc env=henka_scene_environment_default();
    env.sun.enabled=false;env.moon.enabled=false;env.stars.enabled=false;env.intensity=0.f;
    OK(henka_scene_set_environment(scene,env));
    henka_camera camera=henka_camera_create_perspective(1.04f,4.f/3.f,.1f,100.f);
    camera.position=(henka_vec3){0,0,0};CHECK(henka_camera_look_at(&camera,(henka_vec3){0,0,-1}));
    OK(henka_scene_set_camera(scene,&camera));
    OK(scene_box(scene,cube,shader,(henka_vec3){0,0,-7},(henka_vec3){18,12,.1f},(henka_vec4){.06f,.08f,.1f,1}));
    OK(scene_box(scene,cube,shader,(henka_vec3){-1.6f,0,-4},(henka_vec3){.03f,2.f,.1f},(henka_vec4){.7f,.4f,.2f,1}));
    for(unsigned i=0;i<5U;++i)CHECK(render(engine,scene,i==4U?old_path:NULL));
    henka_engine_diagnostics before={0},unchanged={0},after_set={0},after_frame={0},next={0};
    OK(henka_engine_get_diagnostics(engine,&before));
    CHECK(before.rendered_temporal_history_valid&&before.rendered_temporal_resolve_count>0U);
    OK(henka_engine_set_viewport_exposure(engine,-0.f));
    CHECK(signbit(henka_engine_get_viewport_exposure(engine)));
    OK(henka_engine_set_viewport_exposure(engine,0.f));
    CHECK(!signbit(henka_engine_get_viewport_exposure(engine)));
    CHECK(henka_engine_set_viewport_exposure(engine,NAN)==HENKA_ERROR_INVALID_ARGUMENT);
    OK(henka_engine_get_diagnostics(engine,&unchanged));
    CHECK(unchanged.rendered_temporal_history_valid&&
        unchanged.rendered_temporal_invalidation_count==before.rendered_temporal_invalidation_count&&
        henka_engine_get_viewport_exposure(engine)==0.f);
    /* Multiple authored changes before presentation invalidate once. */
    OK(henka_engine_set_viewport_exposure(engine,1.f));
    OK(henka_engine_set_viewport_exposure(engine,2.f));OK(henka_engine_get_diagnostics(engine,&after_set));
    CHECK(render(engine,scene,changed_path));OK(henka_engine_get_diagnostics(engine,&after_frame));
    CHECK(render(engine,scene,NULL));OK(henka_engine_get_diagnostics(engine,&next));
    const bool transition_ok=!after_set.rendered_temporal_history_valid&&
        after_set.rendered_temporal_invalidation_count==before.rendered_temporal_invalidation_count+1U&&
        strcmp(after_set.rendered_temporal_invalidation_reason,"viewport exposure changed")==0&&
        after_frame.rendered_temporal_resolve_count==before.rendered_temporal_resolve_count&&
        after_frame.rendered_temporal_history_valid&&
        next.rendered_temporal_resolve_count==after_frame.rendered_temporal_resolve_count+1U;
    printf("Manual EV transition: settled resolve %llu, set history valid=%d reason=%s, first resolve %llu, subsequent %llu\n",
        (unsigned long long)before.rendered_temporal_resolve_count,after_set.rendered_temporal_history_valid?1:0,
        after_set.rendered_temporal_invalidation_reason,(unsigned long long)after_frame.rendered_temporal_resolve_count,
        (unsigned long long)next.rendered_temporal_resolve_count);
    OK(henka_engine_set_scene_viewport(engine,(henka_viewport){0,0,W-1,H}));
    OK(henka_engine_set_scene_viewport(engine,(henka_viewport){0,0,W,H}));
    CHECK(render(engine,scene,fresh_path));
    old=read_frame(old_path);changed=read_frame(changed_path);fresh=read_frame(fresh_path);
    CHECK(old&&changed&&fresh);
    int max_delta=0;const double brightening=patch_difference(old,changed,&max_delta);
    const double current_error=patch_difference(fresh,changed,&max_delta);
    printf("Current exposure central brightness change %.3f; changed vs fresh reference mean %.3f max %d RGB levels\n",
        brightening,current_error,max_delta);
    CHECK(transition_ok&&brightening>20.0&&max_delta<=1);
    rc=0;
cleanup:
    free(old);free(changed);free(fresh);
    henka_scene_destroy(scene);henka_mesh_destroy(cube);henka_engine_destroy(engine);
    if(henka_memory_get_allocation_count()!=0U)rc=1;
    if(own_dir&&rc==0){if(remove(old_path)!=0||remove(changed_path)!=0||remove(fresh_path)!=0||REMOVE_DIR(directory)!=0)rc=1;}
    return rc;
}

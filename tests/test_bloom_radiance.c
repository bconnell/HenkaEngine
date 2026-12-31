/* Real native OpenGL regression: an HDR saturated emitter may add
 * nonnegative bloom radiance, but must not darken unrelated RGB channels
 * on an unchanged neutral surface. The independent zero-emission control
 * uses identical geometry and a fresh presentation history. */
#include <henka/engine.h>
#include <henka/memory.h>
#include "henka_internal.h"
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
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); goto done; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
enum {WIDTH=320,HEIGHT=240,HEADER=54,ROW=WIDTH*3};
static unsigned char* read_frame(const char* path)
{
    FILE* file=fopen(path,"rb");
    if(!file)return NULL;
    unsigned char header[HEADER];
    unsigned char* data=NULL;
    if(fread(header,1,HEADER,file)==HEADER && header[0]=='B' && header[1]=='M' &&
        header[10]==HEADER && header[11]==0 && header[12]==0 && header[13]==0 &&
        header[18]==(WIDTH&255) && header[19]==(WIDTH>>8) &&
        ((header[22]==HEIGHT && header[23]==0 && header[24]==0 && header[25]==0) ||
         (header[22]==(256-HEIGHT) && header[23]==255 && header[24]==255 && header[25]==255)) &&
        header[28]==24 && header[29]==0)
    {
        data=malloc((size_t)ROW*HEIGHT);
        if(data && (fread(data,1,(size_t)ROW*HEIGHT,file)!=(size_t)ROW*HEIGHT || fgetc(file)!=EOF))
        {free(data);data=NULL;}
    }
    fclose(file);return data;
}
static int render_fixture(henka_engine* e,henka_scene* s,henka_mesh* mesh,henka_shader* shader,
    const char* path,float emission)
{
    int rc=1;
    henka_camera cam=henka_camera_create_perspective(1.04f,4.f/3.f,.1f,100.f);
    cam.position=(henka_vec3){0,0,0};
    CHECK(henka_camera_look_at(&cam,(henka_vec3){0,0,-1}));
    OK(henka_scene_set_camera(s,&cam));
    henka_scene_environment_desc env=henka_scene_environment_default();
    env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.12f,.12f,.12f};env.intensity=.5f;
    OK(henka_scene_set_environment(s,env));henka_scene_set_ambient_color(s,(henka_vec3){.3f,.3f,.3f});
    for(unsigned i=0;i<2;++i)
    {
        henka_entity entity=henka_scene_create_entity_named(s,i?"Saturated red HDR emitter":"Neutral background");
        CHECK(entity!=HENKA_INVALID_ENTITY);OK(henka_scene_set_entity_mesh(s,entity,mesh));
        henka_transform transform=henka_transform_identity();
        transform.position=(henka_vec3){0,0,i?-6.f:-7.f};
        transform.scale=i?(henka_vec3){.48f,.48f,.1f}:(henka_vec3){14.f,10.f,.1f};
        OK(henka_scene_set_entity_transform(s,entity,transform));
        henka_material material=henka_material_default();material.shader=shader;
        material.base_color=i?(henka_vec4){0,0,0,1}:(henka_vec4){.12f,.12f,.12f,1};
        material.use_lighting=false;material.cast_shadows=false;material.receive_shadows=false;material.roughness=1.f;
        if(i){material.emissive_color=(henka_vec3){1.f,0.f,0.f};material.emissive_strength=emission;}
        OK(henka_scene_set_entity_material(s,entity,material));
    }
    OK(henka_engine_set_scene_viewport(e,(henka_viewport){0,0,WIDTH-1,HEIGHT}));
    OK(henka_engine_set_scene_viewport(e,(henka_viewport){0,0,WIDTH,HEIGHT}));
    henka_engine_diagnostics before={0},after={0};OK(henka_engine_get_diagnostics(e,&before));
    CHECK(before.rendered_bloom_ready&&!before.rendered_temporal_history_valid);
    OK(henka_engine_request_frame_capture(e,path));OK(henka_renderer_begin_frame(e->renderer));
    henka_renderer_clear_frame(e->renderer);OK(henka_renderer_draw_scene(e->renderer,s));OK(henka_renderer_end_frame(e->renderer));
    OK(henka_engine_get_diagnostics(e,&after));
    CHECK(after.rendered_bloom_ready&&after.rendered_temporal_resolve_count==before.rendered_temporal_resolve_count);
    CHECK(after.rendered_scene_budget_dropped_entities==0);rc=0;
done:return rc;
}
int main(int argc,char**argv)
{
    int rc=1,n;bool owns_dir=false;char directory[128],control[4096]={0},emitter[4096]={0};
    henka_engine* engine=NULL;henka_scene* s[2]={NULL,NULL};henka_mesh* mesh=NULL;henka_shader* shader=NULL;
    unsigned char *a=NULL,*b=NULL;size_t red_gain=0,green_loss=0,blue_loss=0;
    if(argc!=1&&argc!=3)return 2;
    const char* assets=argc==3?argv[1]:".";
    const char* out=argc==3?argv[2]:directory;
    if(argc==1)
    {
        n=snprintf(directory,sizeof directory,"bloom-radiance-%lu",(unsigned long)PROCESS_ID());
        CHECK(n>0&&(size_t)n<sizeof directory&&MAKE_DIR(directory)==0);owns_dir=true;
    }
    n=snprintf(control,sizeof control,"%s/control.bmp",out);CHECK(n>0&&(size_t)n<sizeof control);
    n=snprintf(emitter,sizeof emitter,"%s/emitter.bmp",out);CHECK(n>0&&(size_t)n<sizeof emitter);
    henka_engine_config cfg={0};cfg.application_name="Native nonnegative bloom radiance";
    cfg.asset_base_path=assets;cfg.user_data_base_path=out;cfg.window_width=WIDTH;cfg.window_height=HEIGHT;cfg.window_start_hidden=true;
    OK(henka_engine_create(&cfg,&engine));OK(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED));
    OK(henka_mesh_create_cube(engine,&mesh));OK(henka_assets_load_shader(henka_engine_get_asset_manager(engine),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader));
    OK(henka_scene_create(&s[0]));OK(henka_scene_create(&s[1]));
    CHECK(render_fixture(engine,s[0],mesh,shader,control,0.f)==0);
    CHECK(render_fixture(engine,s[1],mesh,shader,emitter,6.f)==0);
    a=read_frame(control);b=read_frame(emitter);CHECK(a&&b);
    for(int y=HEIGHT/2-40;y<HEIGHT/2+40;++y)for(int x=WIDTH/2-40;x<WIDTH/2+40;++x)
    {
        /* The centered emitter occupies fewer than 10 pixels on each
         * side. Exclude its body and immediate geometry edge, then sample
         * only the adjacent neutral background, including the bloom halo. */
        if(abs(x-WIDTH/2)<=12&&abs(y-HEIGHT/2)<=12)continue;
        size_t i=(size_t)y*ROW+(size_t)x*3U;
        /* BMP stores BGR. A one-level allowance is display quantization. */
        if((int)b[i+2]>(int)a[i+2]+1)++red_gain;
        if((int)b[i+1]+1<(int)a[i+1])++green_loss;
        if((int)b[i]+1<(int)a[i])++blue_loss;
    }
    printf("native neutral surface halo: positive red pixels=%zu negative green=%zu negative blue=%zu\n",red_gain,green_loss,blue_loss);
    CHECK(red_gain>100U&&green_loss==0U&&blue_loss==0U);rc=0;
done:
    free(a);free(b);henka_scene_destroy(s[0]);henka_scene_destroy(s[1]);henka_mesh_destroy(mesh);henka_engine_destroy(engine);
    if(henka_memory_get_allocation_count()!=0)rc=1;
    if(owns_dir&&rc==0){if(remove(control)!=0||remove(emitter)!=0||REMOVE_DIR(directory)!=0)rc=1;}
    return rc;
}

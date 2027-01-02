/* Native temporal presentation regression. An independently rendered,
 * higher-resolution current-frame reference is reduced by exact box averages.
 * Compare the initial current-only frame and settled jittered frames for the
 * same authored geometry. Baseline temporal smoothing must not worsen error. */
#include <henka/engine.h>
#include <henka/memory.h>
#include "henka_internal.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define CREATE_DIR(p) _mkdir(p)
#define REMOVE_DIR(p) _rmdir(p)
#define PID() _getpid()
#else
#include <sys/stat.h>
#include <unistd.h>
#define CREATE_DIR(p) mkdir(p,0700)
#define REMOVE_DIR(p) rmdir(p)
#define PID() getpid()
#endif
#define CHECK(x) do { if (!(x)) {fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);goto done;} } while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
enum { W=320,H=240,REFERENCE_SCALE=3,SETTLE=8,SAMPLES=8 };
static unsigned u32le(const unsigned char* p)
{
    return (unsigned)p[0]|((unsigned)p[1]<<8)|((unsigned)p[2]<<16)|((unsigned)p[3]<<24);
}
/* Test-only reader for the exact 24-bit BMP capture contract. Both heights
 * are accepted, normalized to top-down; these fixture widths have no padding. */
static unsigned char* read_frame(const char* path,unsigned w,unsigned h)
{
    FILE* f=fopen(path,"rb");
    unsigned char* data=NULL;
    if(!f)return NULL;
    unsigned char header[54];
    if(fread(header,1,sizeof header,f)==sizeof header&&header[0]=='B'&&header[1]=='M'&&
        u32le(header+10)==sizeof header&&u32le(header+14)==40U&&u32le(header+18)==w&&
        (u32le(header+22)==h||u32le(header+22)==0U-h)&&header[26]==1&&header[27]==0&&
        header[28]==24&&header[29]==0&&u32le(header+30)==0U)
    {
        size_t row=(size_t)w*3U;
        data=malloc(row*h);
        if(data)
        {
            bool ok=true;
            for(unsigned y=0;y<h;++y)
            {
                unsigned destination=u32le(header+22)==h?h-1U-y:y;
                if(fread(data+(size_t)destination*row,1,row,f)!=row){ok=false;break;}
            }
            if(!ok||fgetc(f)!=EOF){free(data);data=NULL;}
        }
    }
    if(fclose(f)!=0){free(data);data=NULL;}
    return data;
}
static henka_result add_box(henka_scene* s,henka_mesh* m,henka_shader* sh,
    henka_vec3 pos,henka_vec3 scale,float tilt,henka_vec4 color)
{
    henka_entity e=henka_scene_create_entity_named(s,"Temporal geometry");
    if(!e)return HENKA_ERROR_OUT_OF_MEMORY;
    henka_transform t=henka_transform_identity();t.position=pos;t.scale=scale;
    t.rotation=henka_quat_from_axis_angle((henka_vec3){0,0,1},tilt);
    henka_material mat=henka_material_default();mat.type=HENKA_MATERIAL_TYPE_UNLIT;
    mat.base_color=color;mat.cast_shadows=false;mat.shader=sh;
    henka_result r=henka_scene_set_entity_mesh(s,e,m);
    if(r==HENKA_SUCCESS)r=henka_scene_set_entity_transform(s,e,t);
    if(r==HENKA_SUCCESS)r=henka_scene_set_entity_material(s,e,mat);
    return r;
}
static bool file_path(char* out,size_t length,const char* dir,unsigned frame,bool ref)
{
    int n=snprintf(out,length,"%s/%s-%02u.bmp",dir,ref?"reference":"frame",frame);
    return n>=0&&(size_t)n<length;
}
static bool run(const char* assets,const char* dir,bool ref)
{
    henka_engine* e=NULL;henka_scene* s=NULL;henka_mesh* cube=NULL;henka_shader* sh=NULL;
    bool pass=false;
    henka_engine_config c={0};c.application_name="Temporal edge quality regression";
    c.asset_base_path=assets;c.user_data_base_path=dir;c.window_width=ref?W*REFERENCE_SCALE:W;
    c.window_height=ref?H*REFERENCE_SCALE:H;c.window_start_hidden=true;
    OK(henka_engine_create(&c,&e));OK(henka_engine_set_viewport_shading_mode(e,HENKA_VIEWPORT_SHADING_RENDERED));
    OK(henka_scene_create(&s));OK(henka_engine_set_scene(e,s));OK(henka_mesh_create_cube(e,&cube));
    OK(henka_assets_load_shader(henka_engine_get_asset_manager(e),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&sh));
    henka_scene_environment_desc env=henka_scene_environment_default();env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;
    env.sun.enabled=false;env.moon.enabled=false;env.stars.enabled=false;
    env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.025f,.025f,.025f};
    OK(henka_scene_set_environment(s,env));
    OK(add_box(s,cube,sh,(henka_vec3){0,0,-8},(henka_vec3){16,10,.1f},0,(henka_vec4){.035f,.06f,.085f,1}));
    for(int i=-6;i<=6;++i)OK(add_box(s,cube,sh,(henka_vec3){i*.34f,0,-4.6f},(henka_vec3){.018f,2.9f,.05f},.14f,(henka_vec4){.75f,.73f,.68f,1}));
    OK(add_box(s,cube,sh,(henka_vec3){0,-.52f,-3.7f},(henka_vec3){3.6f,.065f,.06f},.39f,(henka_vec4){.88f,.2f,.08f,1}));
    OK(add_box(s,cube,sh,(henka_vec3){-.47f,.1f,-3.2f},(henka_vec3){.6f,.75f,.15f},.11f,(henka_vec4){.08f,.4f,.78f,1}));
    henka_camera camera=henka_camera_create_perspective(1.04f,4.f/3.f,.1f,100.f);
    camera.position=(henka_vec3){0,0,0};CHECK(henka_camera_look_at(&camera,(henka_vec3){0,0,-1}));
    OK(henka_scene_set_camera(s,&camera));
    for(unsigned j=0;j<(ref?1U:SETTLE+SAMPLES);++j)
    {
        if(j==0||j>=SETTLE)
        {
            char path[4096];CHECK(file_path(path,sizeof path,dir,j,ref));
            OK(henka_engine_request_frame_capture(e,path));
        }
        OK(henka_renderer_begin_frame(e->renderer));henka_renderer_clear_frame(e->renderer);
        OK(henka_renderer_draw_scene(e->renderer,s));OK(henka_renderer_end_frame(e->renderer));
        henka_engine_diagnostics d={0};OK(henka_engine_get_diagnostics(e,&d));
        CHECK(d.rendered_scene_budget_dropped_entities==0);
        if(ref||j==0)CHECK(d.rendered_temporal_resolve_count==0);
        if(j>=SETTLE)CHECK(d.rendered_temporal_history_valid&&d.rendered_temporal_jitter_enabled&&d.rendered_temporal_resolve_count>0);
    }
    pass=true;
done:
    henka_scene_destroy(s);henka_mesh_destroy(cube);henka_engine_destroy(e);
    return pass&&henka_memory_get_allocation_count()==0;
}
static double measure(const unsigned char* high,const unsigned char* low)
{
    double total=0.0;
    for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x)for(unsigned channel=0;channel<3;++channel)
    {
        unsigned sum=0;
        for(unsigned a=0;a<REFERENCE_SCALE;++a)for(unsigned b=0;b<REFERENCE_SCALE;++b)
            sum+=high[((size_t)(y*REFERENCE_SCALE+a)*(W*REFERENCE_SCALE)+x*REFERENCE_SCALE+b)*3U+channel];
        double target=(double)sum/(REFERENCE_SCALE*REFERENCE_SCALE);
        total+=fabs((double)low[((size_t)y*W+x)*3U+channel]-target);
    }
    return total/(W*H*3U);
}
int main(int argc,char** argv)
{
    bool owns=false,pass=false;
    unsigned char* high=NULL;unsigned char* low=NULL;
    char dir[128],path[4096];
    const char* assets=argc==3?argv[1]:".",*out=argc==3?argv[2]:dir;
    CHECK(argc==1||argc==3);
    if(argc==1)
    {
        int n=snprintf(dir,sizeof dir,"temporal-edge-quality-%lu",(unsigned long)PID());
        CHECK(n>0&&(size_t)n<sizeof dir&&CREATE_DIR(dir)==0);owns=true;
    }
    CHECK(run(assets,out,true)&&run(assets,out,false));
    CHECK(file_path(path,sizeof path,out,0,true));
    high=read_frame(path,W*REFERENCE_SCALE,H*REFERENCE_SCALE);CHECK(high);
    CHECK(file_path(path,sizeof path,out,0,false));
    low=read_frame(path,W,H);CHECK(low);
    double initial=measure(high,low),settled=0.0;
    free(low);low=NULL;
    for(unsigned j=SETTLE;j<SETTLE+SAMPLES;++j)
    {
        CHECK(file_path(path,sizeof path,out,j,false));
        low=read_frame(path,W,H);CHECK(low);
        settled+=measure(high,low);free(low);low=NULL;
    }
    settled/=SAMPLES;
    printf("Native temporal edge reference MAE: current-only=%.9f settled=%.9f\n",initial,settled);
    /* The fixture must actually contain subpixel error, and resolving the
     * stable scene must improve rather than amplify that error. */
    CHECK(initial>0.0&&settled<initial);
    pass=true;
done:
    free(high);free(low);
    if(owns&&pass)
    {
        if(!file_path(path,sizeof path,out,0,true)||remove(path)!=0)pass=false;
        if(!file_path(path,sizeof path,out,0,false)||remove(path)!=0)pass=false;
        for(unsigned j=SETTLE;j<SETTLE+SAMPLES;++j)
            if(!file_path(path,sizeof path,out,j,false)||remove(path)!=0)pass=false;
        if(REMOVE_DIR(out)!=0)pass=false;
    }
    return pass?0:1;
}

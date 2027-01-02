/* Native renderer regression: legal perspective depth values near one are
 * not clear-sky sentinel pixels. A wall in front of every precipitation
 * plane must remain unchanged by rain/snow with no storm flash. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include "henka_internal.h"
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define CREATE_DIRECTORY(p) _mkdir(p)
#define REMOVE_DIRECTORY(p) _rmdir(p)
#define PROCESS_ID() _getpid()
#else
#include <sys/stat.h>
#include <unistd.h>
#define CREATE_DIRECTORY(p) mkdir(p,0700)
#define REMOVE_DIRECTORY(p) rmdir(p)
#define PROCESS_ID() getpid()
#endif
#define O(x) assert((x)==HENKA_SUCCESS)

static void frame(henka_engine* e,henka_scene* scene,const char* path)
{
    if(path)O(henka_engine_request_frame_capture(e,path));
    O(henka_renderer_begin_frame(e->renderer));henka_renderer_clear_frame(e->renderer);
    O(henka_renderer_draw_scene(e->renderer,scene));O(henka_renderer_end_frame(e->renderer));
}

static void path_for(char* out,size_t out_bytes,const char* dir,const char* label,unsigned int kind)
{
    const int n=snprintf(out,out_bytes,"%s/%s-%u.bmp",dir,label,kind);
    assert(n>0&&(size_t)n<out_bytes);
}

static FILE* open_read_frame(const char* path)
{
#if defined(_WIN32)
    FILE* f=NULL;
    return fopen_s(&f,path,"rb")==0?f:NULL;
#else
    return fopen(path,"rb");
#endif
}

static size_t differing_channels(const char* a,const char* b,unsigned int threshold)
{
    FILE *fa=open_read_frame(a),*fb=open_read_frame(b);assert(fa&&fb);
    unsigned char ha[54],hb[54];assert(fread(ha,1,sizeof ha,fa)==sizeof ha&&fread(hb,1,sizeof hb,fb)==sizeof hb);
    assert(memcmp(ha,hb,sizeof ha)==0);
    size_t n=0U,changed=0U;int va,vb;
    while((va=fgetc(fa))!=EOF){vb=fgetc(fb);assert(vb!=EOF);++n;if((unsigned int)abs(va-vb)>threshold)++changed;}
    assert(fgetc(fb)==EOF&&n==320U*240U*3U);
    assert(fclose(fa)==0&&fclose(fb)==0);return changed;
}

static void capture(henka_engine* engine,henka_scene* scene,const char* path,
    henka_scene_precipitation_desc w)
{
    O(henka_scene_set_precipitation(scene,w));
    const uint64_t revision=henka_scene_get_render_revision(scene);
    for(unsigned int i=0U;i<5U;++i)frame(engine,scene,i==4U?path:NULL);
    assert(henka_scene_get_render_revision(scene)==revision);
}

static bool verify_camera(henka_engine* e,henka_mesh* mesh,henka_shader* shader,
    const char* dir,float near_plane,unsigned int kind)
{
    henka_scene* scene=NULL;O(henka_scene_create(&scene));
    henka_camera camera=henka_camera_create_perspective(1.04f,4.0f/3.0f,near_plane,100.0f);
    camera.position=(henka_vec3){0,0,0};assert(henka_camera_look_at(&camera,(henka_vec3){0,0,-1}));
    O(henka_scene_set_camera(scene,&camera));
    henka_scene_environment_desc env=henka_scene_environment_default();env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;
    env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.05f,.05f,.05f};
    O(henka_scene_set_environment(scene,env));henka_scene_set_ambient_color(scene,(henka_vec3){.45f,.45f,.45f});
    const henka_entity wall=henka_scene_create_entity_named(scene,"Near opaque precipitation occluder");assert(wall);
    O(henka_scene_set_entity_mesh(scene,wall,mesh));
    henka_transform t=henka_transform_identity();t.position=(henka_vec3){0,0,-1.2f};t.scale=(henka_vec3){8,8,.1f};
    O(henka_scene_set_entity_transform(scene,wall,t));
    henka_material mat=henka_material_default();mat.base_color=(henka_vec4){.16f,.24f,.32f,1};mat.shader=shader;
    mat.cast_shadows=false;O(henka_scene_set_entity_material(scene,wall,mat));
    const henka_mat4 p=henka_camera_get_projection_matrix(&camera);
    const double z=-1.15;
    const double depth=((double)p.m[10]*z+p.m[14])/((double)p.m[11]*z+p.m[15])*.5+.5;
    assert(depth>0.0&&depth<1.0);if(near_plane<0.001f)assert(depth>0.9999);
    char dry[4096],rain[4096],snow[4096],open_dry[4096],open_rain[4096],open_snow[4096];
    path_for(dry,sizeof dry,dir,"wall-clear",kind);path_for(rain,sizeof rain,dir,"wall-rain",kind);
    path_for(snow,sizeof snow,dir,"wall-snow",kind);path_for(open_dry,sizeof open_dry,dir,"open-clear",kind);
    path_for(open_rain,sizeof open_rain,dir,"open-rain",kind);path_for(open_snow,sizeof open_snow,dir,"open-snow",kind);
    capture(e,scene,dry,(henka_scene_precipitation_desc){0});
    capture(e,scene,rain,(henka_scene_precipitation_desc){.rain=1});
    capture(e,scene,snow,(henka_scene_precipitation_desc){.snow=1});
    O(henka_scene_set_entity_visible(scene,wall,false));
    capture(e,scene,open_dry,(henka_scene_precipitation_desc){0});
    capture(e,scene,open_rain,(henka_scene_precipitation_desc){.rain=1});
    capture(e,scene,open_snow,(henka_scene_precipitation_desc){.snow=1});
    /* A single quantized RGB level can differ in the existing surface
     * temporal/grade path when precipitation presentation is enabled.
     * Count it separately rather than treating it as a visible particle. */
    const size_t wall_visible=differing_channels(dry,open_dry,1U),
        rain_raw=differing_channels(dry,rain,0U),snow_raw=differing_channels(dry,snow,0U),
        rain_leak=differing_channels(dry,rain,1U),snow_leak=differing_channels(dry,snow,1U),
        rain_visible=differing_channels(open_dry,open_rain,1U),snow_visible=differing_channels(open_dry,open_snow,1U);
    printf("near=%.8f wall depth=%.9f wall visible=%zu rain raw=%zu snow raw=%zu rain occlusion differences (>1)=%zu snow occlusion differences (>1)=%zu open rain=%zu snow=%zu\n",
        (double)near_plane,depth,wall_visible,rain_raw,snow_raw,rain_leak,snow_leak,rain_visible,snow_visible);fflush(stdout);
    henka_scene_destroy(scene);
    return wall_visible>10000U&&rain_leak==0U&&snow_leak==0U&&rain_visible>100U&&snow_visible>100U;
}

/* Independent color oracle for the documented peak flash: without visible
 * bolt geometry, the compositor mixes 18% of the sky-flash color into the
 * presented surface. A three-channel tolerance allows two quantization
 * stages. Bolt pixels exceed this by tens of levels. BMP stores BGR. */
static size_t bolt_outliers(const char* dry,const char* peak)
{
    FILE *a=open_read_frame(dry),*b=open_read_frame(peak);assert(a&&b);
    assert(fseek(a,54,SEEK_SET)==0&&fseek(b,54,SEEK_SET)==0);
    const double target[3]={1.0,.84,.76};size_t n=0U,outliers=0U;int x,y;
    while((x=fgetc(a))!=EOF){y=fgetc(b);assert(y!=EOF);const double flash=.82*x+.18*target[n%3U]*255.0;
        if(fabs((double)y-flash)>3.0)++outliers;
        ++n;}
    assert(n==320U*240U*3U&&fgetc(b)==EOF&&fclose(a)==0&&fclose(b)==0);return outliers;
}

static bool verify_storm(henka_engine* e,henka_mesh* mesh,henka_shader* shader,const char* dir)
{
    henka_scene* scene=NULL;O(henka_scene_create(&scene));
    henka_camera c=henka_camera_create_perspective(1.04f,4.0f/3.0f,.00003f,100.0f);
    c.position=(henka_vec3){0,0,0};assert(henka_camera_look_at(&c,(henka_vec3){1,0,0}));
    O(henka_scene_set_camera(scene,&c));
    henka_scene_environment_desc env=henka_scene_environment_default();env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;
    env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.05f,.05f,.05f};O(henka_scene_set_environment(scene,env));
    henka_scene_set_ambient_color(scene,(henka_vec3){.45f,.45f,.45f});
    const henka_entity wall=henka_scene_create_entity_named(scene,"Opaque panel in bolt direction");assert(wall);O(henka_scene_set_entity_mesh(scene,wall,mesh));
    henka_transform t=henka_transform_identity();t.position=(henka_vec3){1.2f,0,0};t.scale=(henka_vec3){.1f,8,8};O(henka_scene_set_entity_transform(scene,wall,t));
    henka_material mat=henka_material_default();mat.base_color=(henka_vec4){.16f,.24f,.32f,1};mat.shader=shader;mat.cast_shadows=false;O(henka_scene_set_entity_material(scene,wall,mat));
    const henka_scene_precipitation_desc flash={.storm_strength=1,.storm_phase=4.3f};
    char wall_dry[4096],wall_peak[4096],open_dry[4096],open_peak[4096];
    path_for(wall_dry,sizeof wall_dry,dir,"storm-wall-clear",0);path_for(wall_peak,sizeof wall_peak,dir,"storm-wall-peak",0);
    path_for(open_dry,sizeof open_dry,dir,"storm-open-clear",0);path_for(open_peak,sizeof open_peak,dir,"storm-open-peak",0);
    capture(e,scene,wall_dry,(henka_scene_precipitation_desc){0});capture(e,scene,wall_peak,flash);
    O(henka_scene_set_entity_visible(scene,wall,false));capture(e,scene,open_dry,(henka_scene_precipitation_desc){0});capture(e,scene,open_peak,flash);
    const size_t wall_bolt=bolt_outliers(wall_dry,wall_peak),open_bolt=bolt_outliers(open_dry,open_peak);
    printf("Actual storm flash-only oracle: opaque bolt channels=%zu open bolt channels=%zu\n",wall_bolt,open_bolt);fflush(stdout);
    henka_scene_destroy(scene);return wall_bolt==0U&&open_bolt>100U;
}

int main(int argc,char** argv)
{
#ifdef _WIN32
    (void)_set_error_mode(_OUT_TO_STDERR);
#endif
    assert(argc==1||argc==3);char owned[128];const char* asset_base=argc==3?argv[1]:".",*out=argc==3?argv[2]:owned;
    if(argc==1){const int n=snprintf(owned,sizeof owned,"weather-opaque-depth-%lu",(unsigned long)PROCESS_ID());assert(n>0&&(size_t)n<sizeof owned&&CREATE_DIRECTORY(owned)==0);}
    const size_t baseline=henka_memory_get_allocation_count();henka_engine* e=NULL;henka_mesh* mesh=NULL;henka_shader* shader=NULL;
    henka_engine_config cfg={0};cfg.application_name="Actual native precipitation depth occlusion";cfg.asset_base_path=asset_base;
    cfg.user_data_base_path=out;cfg.window_width=320;cfg.window_height=240;cfg.window_start_hidden=true;
    O(henka_engine_create(&cfg,&e));O(henka_engine_set_viewport_shading_mode(e,HENKA_VIEWPORT_SHADING_RENDERED));
    O(henka_mesh_create_cube(e,&mesh));O(henka_assets_load_shader(henka_engine_get_asset_manager(e),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader));
    const bool normal=verify_camera(e,mesh,shader,out,.1f,0U);
    const bool close=verify_camera(e,mesh,shader,out,.00003f,1U);
    const bool storm=verify_storm(e,mesh,shader,out);
    henka_mesh_destroy(mesh);henka_engine_destroy(e);
    assert(henka_memory_get_allocation_count()==baseline);
    if(argc==1&&normal&&close&&storm){static const char* names[]={"wall-clear","wall-rain","wall-snow","open-clear","open-rain","open-snow"};
        for(unsigned int kind=0U;kind<2U;++kind)
        {
            for(size_t i=0U;i<6U;++i){char path[4096];path_for(path,sizeof path,out,names[i],kind);assert(remove(path)==0);}
        }
        const char* storm_names[]={"storm-wall-clear","storm-wall-peak","storm-open-clear","storm-open-peak"};
        for(size_t i=0U;i<4U;++i){char path[4096];path_for(path,sizeof path,out,storm_names[i],0U);assert(remove(path)==0);}
        assert(REMOVE_DIRECTORY(out)==0);
    }
    return normal&&close&&storm?EXIT_SUCCESS:EXIT_FAILURE;
}

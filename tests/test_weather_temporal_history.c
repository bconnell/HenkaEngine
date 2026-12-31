/* Actual native GL surface-history acceptance. Two independent perspective
 * sequences have identical dry geometry and final precipitation phase but
 * different earlier moving rain. Weather must never pollute surface history. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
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
typedef struct result {bool ready,valid,jitter,phase_content_stable;uint64_t resolve_delta;henka_scene_precipitation_desc final_weather;} result;
static void frame(henka_engine*e,henka_scene*s,const char*path){
 if(path)O(henka_engine_request_frame_capture(e,path));
 O(henka_renderer_begin_frame(e->renderer));henka_renderer_clear_frame(e->renderer);O(henka_renderer_draw_scene(e->renderer,s));O(henka_renderer_end_frame(e->renderer));
}
/* Reuse only immutable renderer resources. Each sequence has its own live
 * scene identity and a fresh, real target allocation, including jitter phase.
 * The viewport round trip exercises the production history lifecycle. */
static result run(henka_engine*e,henka_scene*s,henka_mesh*mesh,henka_shader*shader,const char*out,int alternate,int mixed){
 henka_engine_diagnostics reset={0};
 O(henka_engine_set_scene_viewport(e,(henka_viewport){0,0,319,240}));
 O(henka_engine_set_scene_viewport(e,(henka_viewport){0,0,320,240}));
 O(henka_engine_get_diagnostics(e,&reset));
 assert(reset.rendered_temporal_history_ready&&!reset.rendered_temporal_history_valid&&!reset.rendered_temporal_jitter_enabled);
 assert(reset.rendered_temporal_jitter_x==0.f&&reset.rendered_temporal_jitter_y==0.f);
 henka_camera view=henka_camera_create_perspective(1.04f,4.f/3.f,.1f,100.f);view.position=(henka_vec3){0,0,0};assert(henka_camera_look_at(&view,(henka_vec3){0,0,-1}));O(henka_scene_set_camera(s,&view));
 henka_scene_environment_desc env=henka_scene_environment_default();env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.08f,.09f,.10f};env.intensity=1.f;O(henka_scene_set_environment(s,env));
 henka_scene_set_ambient_color(s,(henka_vec3){.35f,.34f,.33f});henka_entity wall=henka_scene_create_entity_named(s,"Uniform actual surface behind rain");assert(wall);
 O(henka_scene_set_entity_mesh(s,wall,mesh));henka_transform t=henka_transform_identity();t.position=(henka_vec3){0,0,-12};t.scale=(henka_vec3){14,10,.1f};O(henka_scene_set_entity_transform(s,wall,t));henka_material mat=henka_material_default();mat.base_color=(henka_vec4){.16f,.24f,.32f,1};mat.cast_shadows=false;
 mat.shader=shader;O(henka_scene_set_entity_material(s,wall,mat));
 char dry[4096],wet[4096];snprintf(dry,sizeof dry,"%s/dry-%d-%d.bmp",out,mixed,alternate);snprintf(wet,sizeof wet,"%s/wet-%d-%d.bmp",out,mixed,alternate);
 for(int j=0;j<5;j++)frame(e,s,j==4?dry:NULL);
 henka_engine_diagnostics d={0};O(henka_engine_get_diagnostics(e,&d));assert(d.rendered_temporal_history_valid&&d.rendered_temporal_jitter_enabled&&d.rendered_temporal_resolve_count>reset.rendered_temporal_resolve_count);
 henka_scene_precipitation_desc w={0};w.rain=mixed?.7f:1.f;w.snow=mixed?.35f:0.f;w.storm_strength=mixed?.3f:0.f;w.storm_phase=mixed?3.5f:0.f;w.wind=(henka_vec2){1.f,.5f};O(henka_scene_set_precipitation(s,w));
 uint64_t initial_content=s->content_revision,initial_render=henka_scene_get_render_revision(s),before=d.rendered_temporal_resolve_count;
 bool stable=true;
 for(int j=0;j<8;j++){
  float delta=alternate?(j<4?0.f:.25f):.125f;
  O(henka_scene_advance_precipitation(s,delta));if(s->content_revision!=initial_content)stable=false;
  frame(e,s,j==7?wet:NULL);
 }
 O(henka_engine_get_diagnostics(e,&d));result r={.ready=d.rendered_temporal_history_ready,.valid=d.rendered_temporal_history_valid,.jitter=d.rendered_temporal_jitter_enabled,.phase_content_stable=stable,.resolve_delta=d.rendered_temporal_resolve_count-before};
 O(henka_scene_get_precipitation(s,&r.final_weather));assert(henka_scene_get_render_revision(s)>initial_render);
 printf("Actual sequence kind=%d order=%d wet history ready=%d valid=%d jitter=%d resolves=%llu phase-only content-stable=%d offset %.6f %.6f %.6f\n",mixed,alternate,r.ready,r.valid,r.jitter,(unsigned long long)r.resolve_delta,r.phase_content_stable,r.final_weather.rain_offset.x,r.final_weather.rain_offset.y,r.final_weather.rain_offset.z);fflush(stdout);
 return r;
}
static unsigned char*readfile(const char*name,size_t*n){FILE*f=fopen(name,"rb");assert(f&&fseek(f,0,SEEK_END)==0);long len=ftell(f);assert(len>54);*n=(size_t)len;rewind(f);unsigned char*b=malloc(*n);assert(b&&fread(b,1,*n,f)==*n);fclose(f);return b;}
static size_t changes(const char*out,const char*a,const char*b,unsigned threshold){
 char aa[4096],bb[4096];snprintf(aa,sizeof aa,"%s/%s",out,a);snprintf(bb,sizeof bb,"%s/%s",out,b);size_t an,bn;unsigned char*x=readfile(aa,&an),*y=readfile(bb,&bn);assert(an==bn&&an==54U+320U*240U*3U);size_t n=0;for(size_t i=54;i<an;i++)if((unsigned)abs((int)x[i]-(int)y[i])>threshold)n++;free(x);free(y);return n;
}
/* A scene with no opaque surface isolates the precipitation screen rays:
 * a real temporal jitter step must not move authored weather at fixed phase. */
static bool sky_replay(henka_engine*e,henka_scene*s,const char*out){
 henka_engine_diagnostics a={0},b={0};
 O(henka_engine_set_scene_viewport(e,(henka_viewport){0,0,319,240}));
 O(henka_engine_set_scene_viewport(e,(henka_viewport){0,0,320,240}));
 henka_camera view=henka_camera_create_perspective(1.04f,4.f/3.f,.1f,100.f);
 view.position=(henka_vec3){0,0,0};assert(henka_camera_look_at(&view,(henka_vec3){0,0,-1}));
 O(henka_scene_set_camera(s,&view));
 henka_scene_environment_desc env=henka_scene_environment_default();env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;
 env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.08f,.09f,.10f};env.intensity=1.f;
 O(henka_scene_set_environment(s,env));
 char clear[4096],first[4096],replay[4096];
 snprintf(clear,sizeof clear,"%s/sky-clear.bmp",out);
 snprintf(first,sizeof first,"%s/sky-wet-a.bmp",out);
 snprintf(replay,sizeof replay,"%s/sky-wet-b.bmp",out);
 frame(e,s,NULL);frame(e,s,clear);
 henka_scene_precipitation_desc w={0};w.rain=.8f;w.snow=.4f;w.storm_strength=.5f;w.storm_phase=4.3f;
 O(henka_scene_set_precipitation(s,w));frame(e,s,NULL);frame(e,s,NULL);
 const uint64_t revision=henka_scene_get_render_revision(s);
 frame(e,s,first);O(henka_engine_get_diagnostics(e,&a));
 frame(e,s,replay);O(henka_engine_get_diagnostics(e,&b));
 size_t visible=changes(out,"sky-clear.bmp","sky-wet-a.bmp",3);
 size_t differing=changes(out,"sky-wet-a.bmp","sky-wet-b.bmp",0);
 printf("Actual fixed-phase sky: weather channels=%zu replay differences=%zu jitter %.7f,%.7f -> %.7f,%.7f\n",
  visible,differing,a.rendered_temporal_jitter_x,a.rendered_temporal_jitter_y,
  b.rendered_temporal_jitter_x,b.rendered_temporal_jitter_y);fflush(stdout);
 return a.rendered_temporal_history_valid&&b.rendered_temporal_history_valid&&
  a.rendered_temporal_jitter_enabled&&b.rendered_temporal_jitter_enabled&&
  (a.rendered_temporal_jitter_x!=b.rendered_temporal_jitter_x||a.rendered_temporal_jitter_y!=b.rendered_temporal_jitter_y)&&
  henka_scene_get_render_revision(s)==revision&&visible>100U&&differing==0U;
}
/* Actual rendered weather must lean with the same wind used for phase motion
 * and shelter. Keep the phase fixed: opposite winds change the directional
 * correlation of real rain pixels, not just their positions over time. */
static int rain_mask(const unsigned char*clear,const unsigned char*wet,int x,int y){
 size_t i=54U+(size_t)(y*320+x)*3U;
 return abs((int)clear[i]-wet[i])+abs((int)clear[i+1]-wet[i+1])+abs((int)clear[i+2]-wet[i+2]);
}
static double rain_direction_correlation(const unsigned char*clear,const unsigned char*wet,int dx,int dy){
 double ab=0,aa=0,bb=0;
 for(int y=5;y<235;y++)for(int x=5;x<315;x++){
  double a=rain_mask(clear,wet,x,y),b=rain_mask(clear,wet,x+dx,y+dy);
  ab+=a*b;aa+=a*a;bb+=b*b;
 }
 return aa>0&&bb>0?ab/sqrt(aa*bb):0.;
}
static const char* rain_direction_names[]={"rain-direction-clear.bmp","rain-direction-zero.bmp",
 "rain-direction-east.bmp","rain-direction-west.bmp","rain-direction-replay.bmp",
 "rain-direction-extreme.bmp"};
static bool rain_direction(henka_engine*e,henka_scene*s,const char*out){
 O(henka_engine_set_scene_viewport(e,(henka_viewport){0,0,319,240}));
 O(henka_engine_set_scene_viewport(e,(henka_viewport){0,0,320,240}));
 henka_camera view=henka_camera_create_perspective(1.04719755f,4.f/3.f,.1f,100.f);
 view.position=(henka_vec3){0,0,0};assert(henka_camera_look_at(&view,(henka_vec3){0,0,-1}));
 O(henka_scene_set_camera(s,&view));
 henka_scene_environment_desc env=henka_scene_environment_default();env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;
 env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.05f,.05f,.05f};env.intensity=1.f;
 O(henka_scene_set_environment(s,env));
 const float wind[]={0,0,9,-9,0,100};
 unsigned char*frames[6]={0};
 for(unsigned i=0;i<6U;i++){
  henka_scene_precipitation_desc w={0};w.rain=i?1.f:0.f;w.wind=(henka_vec2){wind[i],i==5U?100.f:0.f};
  O(henka_scene_set_precipitation(s,w));
  char path[4096];int n=snprintf(path,sizeof path,"%s/%s",out,rain_direction_names[i]);assert(n>0&&(size_t)n<sizeof path);
  frame(e,s,NULL);frame(e,s,path);
  size_t len=0;frames[i]=readfile(path,&len);assert(len==54U+320U*240U*3U);
 }
 size_t visible=changes(out,rain_direction_names[0],rain_direction_names[1],0);
 size_t east=changes(out,rain_direction_names[1],rain_direction_names[2],0);
 size_t west=changes(out,rain_direction_names[1],rain_direction_names[3],0);
 size_t replay=changes(out,rain_direction_names[1],rain_direction_names[4],0);
 size_t extreme=changes(out,rain_direction_names[0],rain_direction_names[5],0);
 /* Capture BMPs may be top-down or bottom-up (signed height).
  * Positive X wind moves the rain down/right in the displayed image. */
 const int dy=(frames[0][25]&0x80U)?4:-4;
 for(unsigned i=1;i<6U;i++)assert(memcmp(frames[0]+18,frames[i]+18,8)==0);
 double e_bias=rain_direction_correlation(frames[0],frames[2],2,dy)-rain_direction_correlation(frames[0],frames[2],-2,dy);
 double w_bias=rain_direction_correlation(frames[0],frames[3],2,dy)-rain_direction_correlation(frames[0],frames[3],-2,dy);
 printf("Fixed-phase wind/rain: visible=%zu east=%zu west=%zu replay=%zu extreme=%zu directional bias %.6f, %.6f\n",visible,east,west,replay,extreme,e_bias,w_bias);fflush(stdout);
 for(unsigned i=0;i<6U;i++)free(frames[i]);
 return visible>300U&&east>300U&&west>300U&&replay==0U&&extreme>300U&&e_bias>.02&&w_bias<-.02;
}
int main(int ac,char**av){
#ifdef _WIN32
 (void)_set_error_mode(_OUT_TO_STDERR);
#endif
 assert(ac==1||ac==3);char owned[128];const char*assets=ac==3?av[1]:".",*out=ac==3?av[2]:owned;
 if(ac==1){int n=snprintf(owned,sizeof owned,"weather-temporal-history-%lu",(unsigned long)PROCESS_ID());assert(n>0&&(size_t)n<sizeof owned&&CREATE_DIRECTORY(owned)==0);}
 henka_engine*e=NULL;henka_mesh*mesh=NULL;henka_shader*shader=NULL;henka_scene*scenes[2][2]={{NULL,NULL},{NULL,NULL}};henka_scene*sky=NULL;henka_engine_config c={0};
 c.application_name="Weather-free perspective surface history regression";c.asset_base_path=assets;c.user_data_base_path=out;c.window_width=320;c.window_height=240;c.window_start_hidden=true;
 O(henka_engine_create(&c,&e));O(henka_engine_set_viewport_shading_mode(e,HENKA_VIEWPORT_SHADING_RENDERED));
 O(henka_mesh_create_cube(e,&mesh));
 O(henka_assets_load_shader(henka_engine_get_asset_manager(e),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader));
 /* Keep all five scenes alive until all runs finish. No address reuse. */
 O(henka_scene_create(&sky));
 for(int kind=0;kind<2;kind++)for(int order=0;order<2;order++)O(henka_scene_create(&scenes[kind][order]));
 bool pass=true;
 for(int kind=0;kind<2;kind++){
  result a=run(e,scenes[kind][0],mesh,shader,out,0,kind);
  result b=run(e,scenes[kind][1],mesh,shader,out,1,kind);
  assert(a.final_weather.rain_offset.x==b.final_weather.rain_offset.x&&a.final_weather.rain_offset.y==b.final_weather.rain_offset.y&&a.final_weather.rain_offset.z==b.final_weather.rain_offset.z);
  assert(a.final_weather.snow_offset.x==b.final_weather.snow_offset.x&&a.final_weather.snow_offset.y==b.final_weather.snow_offset.y&&a.final_weather.snow_offset.z==b.final_weather.snow_offset.z&&a.final_weather.storm_phase==b.final_weather.storm_phase);
  char dry0[32],dry1[32],wet0[32],wet1[32];
  snprintf(dry0,sizeof dry0,"dry-%d-0.bmp",kind);snprintf(dry1,sizeof dry1,"dry-%d-1.bmp",kind);
  snprintf(wet0,sizeof wet0,"wet-%d-0.bmp",kind);snprintf(wet1,sizeof wet1,"wet-%d-1.bmp",kind);
  size_t dry=changes(out,dry0,dry1,0),wet=changes(out,wet0,wet1,0),rain=changes(out,dry0,wet0,3);
  printf("Kind %d two independent exact final images: dry differing channels=%zu wet differing channels=%zu actual weather changed (>3)=%zu\n",kind,dry,wet,rain);fflush(stdout);
  pass=pass&&a.ready&&b.ready&&a.valid&&b.valid&&a.jitter&&b.jitter&&a.resolve_delta>=3&&b.resolve_delta>=3&&a.phase_content_stable&&b.phase_content_stable&&dry==0&&wet==0&&rain>100;
 }
 pass=sky_replay(e,sky,out)&&pass;
 pass=rain_direction(e,sky,out)&&pass;
 henka_scene_destroy(sky);
 for(int kind=0;kind<2;kind++)for(int order=0;order<2;order++)henka_scene_destroy(scenes[kind][order]);
 henka_mesh_destroy(mesh);henka_engine_destroy(e);assert(henka_memory_get_allocation_count()==0);
 assert(pass);
 if(ac==1){
  for(int kind=0;kind<2;kind++)for(int j=0;j<2;j++)for(int wet=0;wet<2;wet++){
   char p[256];int n=snprintf(p,sizeof p,"%s/%s-%d-%d.bmp",owned,wet?"wet":"dry",kind,j);assert(n>0&&(size_t)n<sizeof p&&remove(p)==0);
  }
  const char*sky_names[]={"sky-clear.bmp","sky-wet-a.bmp","sky-wet-b.bmp"};
  for(unsigned i=0U;i<3U;i++){char p[256];int n=snprintf(p,sizeof p,"%s/%s",owned,sky_names[i]);assert(n>0&&(size_t)n<sizeof p&&remove(p)==0);}
  for(unsigned i=0;i<6U;i++){char p[256];int n=snprintf(p,sizeof p,"%s/%s",owned,rain_direction_names[i]);assert(n>0&&(size_t)n<sizeof p&&remove(p)==0);}
  assert(REMOVE_DIRECTORY(owned)==0);
 }
 puts("Actual moving precipitation retains clean perspective surface history without prior-rain contamination PASS");return 0;}

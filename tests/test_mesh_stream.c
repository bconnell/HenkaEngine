#include <henka/engine.h>
#include <henka/assets.h>
#include <henka/model.h>
#include <henka/memory.h>
#include "henka_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <henka/persistence.h>
#if defined(_WIN32)
#include <direct.h>
#include <process.h>
#define MAKE_DIR(p) _mkdir(p)
#define REMOVE_DIR(p) _rmdir(p)
#define PID() _getpid()
#else
#include <sys/stat.h>
#include <unistd.h>
#define MAKE_DIR(p) mkdir(p,0700)
#define REMOVE_DIR(p) rmdir(p)
#define PID() getpid()
#endif
#define R(x) do{if(!(x)){fprintf(stderr,"stream mesh:%d %s\n",__LINE__,#x);exit(1);}}while(0)
#define O(x) R((x)==HENKA_SUCCESS)
static void frame(henka_engine*e,henka_scene*s,const char*path){if(path)O(henka_engine_request_frame_capture(e,path));O(henka_renderer_begin_frame(e->renderer));henka_renderer_clear_frame(e->renderer);O(henka_renderer_draw_scene(e->renderer,s));O(henka_renderer_end_frame(e->renderer));}
static void quad(henka_model_vertex*v,float x,henka_vec4 c){
 for(int i=0;i<4;i++){float sx=i==0||i==3?-1.0f:1.0f,sy=i<2?-1.0f:1.0f;memset(&v[i],0,sizeof v[i]);v[i].position=(henka_vec3){x+sx*.5f,sy*.5f,-3};v[i].normal=(henka_vec3){0,0,1};v[i].tangent=(henka_vec4){1,0,0,1};v[i].tangent_valid=true;v[i].uv=(henka_vec2){(sx+1)*.5f,(sy+1)*.5f};v[i].color=c;}
}
static void check_color(const char* path,bool red)
{
 FILE* f=NULL;
#if defined(_WIN32)
 R(fopen_s(&f,path,"rb")==0);
#else
 f=fopen(path,"rb");
#endif
 R(f);unsigned char header[54];R(fread(header,1,sizeof header,f)==sizeof header);R(header[0]=='B'&&header[1]=='M');
 unsigned offset=(unsigned)header[10]|(unsigned)header[11]<<8|(unsigned)header[12]<<16|(unsigned)header[13]<<24;
 uint32_t width=(uint32_t)header[18]|(uint32_t)header[19]<<8|(uint32_t)header[20]<<16|(uint32_t)header[21]<<24;
 uint32_t raw_height=(uint32_t)header[22]|(uint32_t)header[23]<<8|(uint32_t)header[24]<<16|(uint32_t)header[25]<<24;
 R(width==320U&&(raw_height==240U||raw_height==UINT32_MAX-239U)&&header[28]==24&&offset>=54U);
 const unsigned int height=240U;
 R(fseek(f,(long)offset,SEEK_SET)==0);unsigned char row[960];size_t count=0,sum=0;
 for(unsigned int y=0U;y<height;++y){R(fread(row,1,sizeof row,f)==sizeof row);for(unsigned int x=0U;x<width;++x){const unsigned char*b=&row[x*3];if(red?(b[2]>b[1]+20&&b[2]>b[0]+20):(b[1]>b[2]+20&&b[1]>b[0]+20)){count++;sum+=(size_t)x;}}}
 R(fclose(f)==0);R(count>100U);R(red?sum<count*160U:sum>count*160U);
}
int main(int argc,char**argv){
 R(argc==1||argc==2);char owned[256];const char* output=NULL;
 if(argc==1){O(henka_path_ensure_parent_directory("build/test_tmp/mesh-stream-output-anchor"));int n=snprintf(owned,sizeof owned,"build/test_tmp/mesh-stream-%ld",(long)PID());R(n>0&&(size_t)n<sizeof owned&&MAKE_DIR(owned)==0);output=owned;}else output=argv[1];
henka_engine_config config={0};config.application_name="Transactional GPU mesh stream test";config.window_width=320;config.window_height=240;config.asset_base_path=".";henka_engine*e=NULL;O(henka_engine_create(&config,&e));henka_scene*s=NULL;O(henka_scene_create(&s));O(henka_engine_set_scene(e,s));henka_camera camera=henka_camera_create_perspective(1.04f,4.f/3,.1f,100);camera.position=(henka_vec3){0,0,0};R(henka_camera_look_at(&camera,(henka_vec3){0,0,-1}));O(henka_scene_set_camera(s,&camera));O(henka_engine_set_viewport_shading_mode(e,HENKA_VIEWPORT_SHADING_RENDERED));henka_asset_manager*assets=henka_engine_get_asset_manager(e);henka_shader*shader=NULL;O(henka_assets_load_shader(assets,"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader));
 henka_engine_diagnostics before={0},reserved={0},after={0};O(henka_engine_get_diagnostics(e,&before));henka_mesh_stream*stream=NULL;R(henka_mesh_stream_create(e,4,5,&stream)!=HENKA_SUCCESS&&!stream);O(henka_mesh_stream_create(e,4,6,&stream));R(!henka_mesh_stream_get_mesh(stream));O(henka_engine_get_diagnostics(e,&reserved));R(reserved.renderer_tracked_mesh_count==before.renderer_tracked_mesh_count+2);R(reserved.renderer_tracked_mesh_bytes==before.renderer_tracked_mesh_bytes+2*(4*sizeof(henka_vertex)+6*sizeof(unsigned int)));
 henka_model_vertex vertices[4];const uint32_t index[]={0,1,2,0,2,3};quad(vertices,-.7f,(henka_vec4){1,0,0,1});O(henka_mesh_stream_submit(stream,vertices,4,index,6));henka_mesh*first=henka_mesh_stream_get_mesh(stream);R(first);const uint8_t weights[16]={0};R(henka_renderer_set_terrain_weights(first,weights,4)==HENKA_ERROR_INVALID_ARGUMENT&&henka_mesh_stream_get_mesh(stream)==first);henka_entity entity=henka_scene_create_entity_named(s,"streamed quad");R(entity);O(henka_scene_set_entity_mesh(s,entity,first));henka_material m=henka_material_default();m.shader=shader;m.type=HENKA_MATERIAL_TYPE_VERTEX_COLOR;m.use_lighting=false;m.cast_shadows=false;O(henka_scene_set_entity_material(s,entity,m));
 char path[4096];snprintf(path,sizeof path,"%s/left.bmp",output);frame(e,s,NULL);frame(e,s,path);check_color(path,true);
 uint32_t bad[]={0,1,4,0,2,3};R(henka_mesh_stream_submit(stream,vertices,4,bad,6)!=HENKA_SUCCESS&&henka_mesh_stream_get_mesh(stream)==first);vertices[0].tangent.w=NAN;R(henka_mesh_stream_submit(stream,vertices,4,index,6)!=HENKA_SUCCESS&&henka_mesh_stream_get_mesh(stream)==first);R(henka_mesh_stream_submit(stream,vertices,4,index,9)==HENKA_ERROR_LIMIT&&henka_mesh_stream_get_mesh(stream)==first);
 quad(vertices,.7f,(henka_vec4){0,1,0,1});O(henka_mesh_stream_submit(stream,vertices,4,index,6));henka_mesh*second=henka_mesh_stream_get_mesh(stream);R(second&&second!=first);O(henka_scene_set_entity_mesh(s,entity,second));snprintf(path,sizeof path,"%s/right.bmp",output);frame(e,s,NULL);frame(e,s,path);check_color(path,false);
 for(int i=0;i<100;i++){quad(vertices,((float)(i%7)-3)*.15f,(henka_vec4){0,1,0,1});O(henka_mesh_stream_submit(stream,vertices,4,index,6));R(henka_mesh_stream_get_mesh(stream)==((i%2)==0?first:second));O(henka_scene_set_entity_mesh(s,entity,henka_mesh_stream_get_mesh(stream)));}
 O(henka_engine_get_diagnostics(e,&after));R(after.renderer_tracked_mesh_bytes==reserved.renderer_tracked_mesh_bytes&&after.renderer_tracked_mesh_count==reserved.renderer_tracked_mesh_count);
 /* Borrowed destroy rejected without affecting stream ownership. */
 henka_mesh_destroy(henka_mesh_stream_get_mesh(stream));O(henka_engine_get_diagnostics(e,&after));R(after.renderer_tracked_mesh_count==reserved.renderer_tracked_mesh_count);
 O(henka_mesh_stream_submit(stream,NULL,0,NULL,0));R(!henka_mesh_stream_get_mesh(stream));henka_scene_destroy_entity(s,entity);henka_mesh_stream_destroy(stream);O(henka_engine_get_diagnostics(e,&after));R(after.renderer_tracked_mesh_bytes==before.renderer_tracked_mesh_bytes&&after.renderer_tracked_mesh_count==before.renderer_tracked_mesh_count);
 printf("PASS 102 valid GPU publications, invalid data retains active mesh; reserved %llu GPU bytes, exact two reusable allocations, released clean\n",(unsigned long long)(reserved.renderer_tracked_mesh_bytes-before.renderer_tracked_mesh_bytes));henka_scene_destroy(s);henka_engine_destroy(e);R(henka_memory_get_allocation_count()==0);if(argc==1){R(remove(path)==0);snprintf(path,sizeof path,"%s/left.bmp",output);R(remove(path)==0);R(REMOVE_DIR(output)==0);}return 0;}

/* Real imported glTF material and framebuffer regression. Primitive-owned
 * COLOR_0 must multiply shared lit materials, including alpha masking, without
 * changing plain primitives or suppressing genuine directional/local shadows. */
#include <henka/engine.h>
#include <henka/assets.h>
#include <henka/model.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include "henka_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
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
#include "gltf_vertex_color_fixture.inc"

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); goto done; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)

enum {WIDTH=320, HEIGHT=240, HEADER=54, ROW=WIDTH*3, PATH_BYTES=4096};
static const char* const fixture_names[]={"flat.gltf","textured.gltf","mask.gltf","opaque.gltf","default.gltf","emissive.gltf"};
static const char* const fixture_values[]={flat_fixture,textured_fixture,masked_fixture,opaque_fixture,default_fixture,emissive_fixture};
static const char* const capture_names[]={"flat.bmp","textured.bmp","point-mask-reference.bmp","point-mask-shadow.bmp",
    "point-opaque-reference.bmp","point-opaque-shadow.bmp","spot-mask-reference.bmp","spot-mask-shadow.bmp",
    "spot-opaque-reference.bmp","spot-opaque-shadow.bmp","directional-mask-reference.bmp","directional-mask-shadow.bmp",
    "directional-opaque-reference.bmp","directional-opaque-shadow.bmp"};

static bool make_path(char out[PATH_BYTES], const char* root,const char* name)
{
    const int n=snprintf(out,PATH_BYTES,"%s/%s",root,name);
    return n>0&&(size_t)n<PATH_BYTES;
}

static FILE* open_file(const char* path,const char* mode)
{
#ifdef _WIN32
    FILE* file=NULL;
    return fopen_s(&file,path,mode)==0?file:NULL;
#else
    return fopen(path,mode);
#endif
}

static bool write_fixture(const char* path,const char* data)
{
    FILE* file=open_file(path,"wb");
    if(file==NULL)return false;
    const size_t length=strlen(data);
    const bool written=fwrite(data,1,length,file)==length;
    return fclose(file)==0&&written;
}

static uint32_t read_u32(const unsigned char* p)
{
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}

static unsigned char* read_frame(const char* path)
{
    FILE* file=open_file(path,"rb");
    if(file==NULL)return NULL;
    unsigned char header[HEADER],*data=NULL;
    if(fread(header,1,HEADER,file)==HEADER&&header[0]=='B'&&header[1]=='M'&&
        read_u32(header+10)==HEADER&&read_u32(header+18)==WIDTH&&
        (read_u32(header+22)==HEIGHT||read_u32(header+22)==UINT32_MAX-(HEIGHT-1U))&&
        header[28]==24&&header[29]==0)
    {
        data=malloc((size_t)ROW*HEIGHT);
        if(data!=NULL&&(fread(data,1,(size_t)ROW*HEIGHT,file)!=(size_t)ROW*HEIGHT||fgetc(file)!=EOF))
        {free(data);data=NULL;}
    }
    fclose(file);
    return data;
}

/* Regions are symmetric about the vertical midpoint, independent of BMP row
 * orientation. Native display RGB, not source pixel substitution. */
static void sample(const unsigned char* data,int x,double rgb[3])
{
    const double count=17.0*17.0;
    memset(rgb,0,3U*sizeof(*rgb));
    for(int y=HEIGHT/2-8;y<=HEIGHT/2+8;++y)
        for(int i=x-8;i<=x+8;++i)
        {
            const size_t offset=(size_t)y*ROW+(size_t)i*3U;
            rgb[0]+=data[offset+2];rgb[1]+=data[offset+1];rgb[2]+=data[offset];
        }
    for(size_t i=0U;i<3U;++i)rgb[i]/=count;
}

static henka_result frame(henka_engine* engine,henka_scene* scene,const char* path)
{
    henka_result r=HENKA_SUCCESS;
    if(path!=NULL&&(r=henka_engine_request_frame_capture(engine,path))!=HENKA_SUCCESS)return r;
    if((r=henka_renderer_begin_frame(engine->renderer))!=HENKA_SUCCESS)return r;
    henka_renderer_clear_frame(engine->renderer);
    if((r=henka_renderer_draw_scene(engine->renderer,scene))!=HENKA_SUCCESS)
    { (void)henka_renderer_abort_frame(engine->renderer);return r; }
    return henka_renderer_end_frame(engine->renderer);
}

static int check_defaults(henka_engine* engine,henka_shader* shader,const char* directory)
{
    int rc=1;char path[PATH_BYTES];henka_scene* scene=NULL;
    henka_asset_manager* manager=henka_engine_get_asset_manager(engine);
    henka_material_asset *base=NULL,*emissive=NULL;henka_mesh* mesh=NULL;henka_material material;
    henka_gltf_scene_asset* source=NULL;size_t count=0U;
    CHECK(make_path(path,directory,fixture_names[4]));
    OK(henka_assets_load_gltf_material_asset(manager,path,shader,&base));
    OK(henka_assets_get_material_asset_material(base,&material));
    CHECK(material.metallic==1.f&&material.roughness==1.f&&material.emissive_strength==1.f&&material.emissive_color.x==0.f);
    OK(henka_assets_load_gltf_mesh_with_material(manager,path,shader,&mesh,&material));
    CHECK(mesh!=NULL&&material.metallic==1.f&&material.roughness==1.f&&material.emissive_strength==1.f);
    OK(henka_scene_create(&scene));OK(henka_assets_load_gltf_scene_asset(manager,path,shader,&source));
    OK(henka_assets_instantiate_gltf_scene(manager,source,scene,"no material ",&count));CHECK(count==1U);
    OK(henka_scene_get_entity_material(scene,henka_scene_get_entity_at_index(scene,0U),&material));
    CHECK(material.metallic==1.f&&material.roughness==1.f&&material.emissive_strength==1.f&&material.emissive_color.x==0.f);
    CHECK(make_path(path,directory,fixture_names[5]));
    OK(henka_assets_load_gltf_material_asset(manager,path,shader,&emissive));
    OK(henka_assets_get_material_asset_material(emissive,&material));
    CHECK(material.metallic==.25f&&material.roughness==1.f&&material.emissive_strength==1.f&&material.emissive_color.x==1.f);
    CHECK(henka_material_default().metallic==0.f&&henka_material_default().roughness==.5f&&henka_material_default().emissive_strength==0.f);
    rc=0;
done:henka_scene_destroy(scene);return rc;
}

static int check_color(henka_engine* engine,henka_shader* shader,const char* directory)
{
    int rc=1;char path[PATH_BYTES];henka_scene* scene=NULL;unsigned char* data=NULL;
    henka_asset_manager* manager=henka_engine_get_asset_manager(engine);
    for(size_t variant=0U;variant<2U;++variant)
    {
        henka_gltf_scene_asset* asset=NULL;size_t count=0U;
        henka_camera cam=henka_camera_create_perspective(1.04f,4.f/3.f,.1f,100.f);
        cam.position=(henka_vec3){0,0,0};CHECK(henka_camera_look_at(&cam,(henka_vec3){0,0,-1}));
        OK(henka_scene_create(&scene));OK(henka_scene_set_camera(scene,&cam));
        CHECK(make_path(path,directory,fixture_names[variant]));
        henka_model_data flattened={0};
        OK(henka_model_data_load_gltf(path,&flattened));
        const bool flattened_colors=flattened.has_vertex_colors;
        henka_model_data_destroy(&flattened);CHECK(flattened_colors);
        OK(henka_assets_load_gltf_scene_asset(manager,path,shader,&asset));
        CHECK(asset->data.primitive_count==3U&&asset->data.material_count==1U);
        CHECK(asset->data.primitives[0].has_vertex_colors&&asset->data.primitives[1].has_vertex_colors&&
            !asset->data.primitives[2].has_vertex_colors);
        OK(henka_assets_instantiate_gltf_scene(manager,asset,scene,"fixture ",&count));CHECK(count==3U);
        for(size_t i=0;i<count;++i)
        {
            henka_material material;const henka_material_asset* binding=NULL;
            const henka_entity entity=henka_scene_get_entity_at_index(scene,i);
            OK(henka_scene_get_entity_material(scene,entity,&material));
            OK(henka_scene_get_entity_material_asset(scene,entity,&binding));
            CHECK(material.type==HENKA_MATERIAL_TYPE_LIT&&material.alpha_mode==HENKA_MATERIAL_ALPHA_MASKED&&binding==asset->material_assets[0]);
        }
        CHECK(make_path(path,directory,capture_names[variant]));
        OK(frame(engine,scene,NULL));OK(frame(engine,scene,path));data=read_frame(path);CHECK(data!=NULL);
        double left[3],center[3],right[3],sky[3];
        sample(data,84,left);sample(data,160,center);sample(data,236,right);sample(data,20,sky);
        printf("glTF %s: red %.2f/%.2f/%.2f, mask %.2f/%.2f/%.2f, plain %.2f/%.2f/%.2f\n",
            variant?"texture":"flat",left[0],left[1],left[2],center[0],center[1],center[2],right[0],right[1],right[2]);
        CHECK(left[0]>left[1]+30&&left[0]>left[2]+30);
        for(size_t i=0;i<3U;++i)CHECK(fabs(center[i]-sky[i])<=4.f);
        CHECK(right[0]>80&&right[1]>80&&right[2]>80);
        if(variant)CHECK(right[2]>right[0]+15&&fabs(left[0]-right[0])<8);
        else CHECK(fabs(right[0]-right[1])<12&&fabs(right[0]-right[2])<12&&fabs(left[0]-right[0])<8);
        free(data);data=NULL;henka_scene_destroy(scene);scene=NULL;
    }
    rc=0;
done:free(data);henka_scene_destroy(scene);return rc;
}

static int check_shadows(henka_engine* engine,henka_shader* shader,const char* directory)
{
    int rc=1;henka_scene* scene=NULL;henka_mesh* receiver_mesh=NULL;char path[PATH_BYTES];unsigned char *a=NULL,*b=NULL;
    henka_gltf_scene_asset* sources[2]={0};henka_entity caster[2]={0};henka_material cm[2];size_t count=0U;
    henka_camera cam=henka_camera_create_perspective(1.04f,4.f/3.f,.1f,100.f);cam.position=(henka_vec3){0,0,4};
    henka_scene_render_settings settings;henka_scene_environment_desc env;
    henka_asset_manager*m=henka_engine_get_asset_manager(engine);
    CHECK(henka_camera_look_at(&cam,(henka_vec3){0,0,0}));
    OK(henka_scene_create(&scene));OK(henka_scene_set_camera(scene,&cam));
    OK(henka_scene_get_render_settings(scene,&settings));OK(henka_scene_get_environment(scene,&env));
    settings.light_intensity=0.f; settings.ambient_color=(henka_vec3){.01f,.01f,.01f};
    env.intensity=0.f;env.sun.intensity=0.f;env.moon.intensity=0.f;
    OK(henka_scene_set_render_settings(scene,settings));OK(henka_scene_set_environment(scene,env));
    OK(henka_mesh_create_cube(engine,&receiver_mesh));
    const henka_entity receiver=henka_scene_create_entity_named(scene,"native receiver");CHECK(receiver!=HENKA_INVALID_ENTITY);
    OK(henka_scene_set_entity_mesh(scene,receiver,receiver_mesh));
    henka_transform transform=henka_transform_identity();transform.scale=(henka_vec3){4,3,.03f};
    OK(henka_scene_set_entity_transform(scene,receiver,transform));
    henka_material rm=henka_material_default();rm.shader=shader;rm.base_color=(henka_vec4){.7f,.7f,.7f,1};
    rm.roughness=.7f;rm.receive_shadows=true;rm.cast_shadows=false;
    OK(henka_scene_set_entity_material(scene,receiver,rm));
    for(size_t i=0;i<2U;++i)
    {
        const size_t before=henka_scene_get_entity_count(scene);
        CHECK(make_path(path,directory,fixture_names[2U+i]));
        OK(henka_assets_load_gltf_scene_asset(m,path,shader,&sources[i]));
        OK(henka_assets_instantiate_gltf_scene(m,sources[i],scene,"caster ",&count));CHECK(count==1U);
        caster[i]=henka_scene_get_entity_at_index(scene,before);CHECK(caster[i]!=HENKA_INVALID_ENTITY);
        OK(henka_scene_get_entity_material(scene,caster[i],&cm[i]));
        CHECK(cm[i].alpha_mode==HENKA_MATERIAL_ALPHA_MASKED&&cm[i].double_sided);
        cm[i].receive_shadows=false;OK(henka_scene_set_entity_visible(scene,caster[i],false));
    }
    uint32_t light_id=0U;
    henka_scene_light_desc light={HENKA_SCENE_LIGHT_POINT,{-2.f,1.2f,1.8f},{0,0,-1},{1,1,1},12.f,12.f,1.f,.5f,true, {0}};
    OK(henka_scene_add_light(scene,light,&light_id));
    for(size_t kind=0;kind<3U;++kind)
    {
        light.type=kind?HENKA_SCENE_LIGHT_SPOT:HENKA_SCENE_LIGHT_POINT;
        light.direction=henka_vec3_normalize((henka_vec3){2.f,-1.2f,-1.8f});
        light.inner_cone_cosine=.8f;light.outer_cone_cosine=.6f;
        light.enabled=kind!=2U;OK(henka_scene_update_light(scene,light_id,light));
        settings.light_intensity=kind==2U?3.f:0.f;
        settings.light_direction=light.direction;settings.light_color=(henka_vec3){1,1,1};
        OK(henka_scene_set_render_settings(scene,settings));
        for(size_t i=0;i<2U;++i)
        {
            OK(henka_scene_set_entity_visible(scene,caster[i],true));OK(henka_scene_set_entity_visible(scene,caster[1-i],false));
            /* Warm the actual scene and shadow targets before the pair. Each
             * cast-shadows transition below changes scene content and resets
             * temporal camera/history authority. The first rendered frame
             * must be unjittered, otherwise comparing different Halton
             * offsets can measure sampling rather than shadow casting. */
            OK(frame(engine,scene,NULL));
            for(size_t pass=0;pass<2U;++pass)
            {
                henka_engine_diagnostics previous={0},captured={0};
                OK(henka_engine_get_diagnostics(engine,&previous));
                cm[i].cast_shadows=pass==1U;OK(henka_scene_set_entity_material(scene,caster[i],cm[i]));
                CHECK(make_path(path,directory,capture_names[2U+kind*4U+i*2U+pass]));
                OK(frame(engine,scene,path));
                OK(henka_engine_get_diagnostics(engine,&captured));
                printf("native shadow pair %zu/%zu/%zu: jitter=%d %.9g/%.9g, temporal resolve delta=%llu\n",
                    kind,i,pass,captured.rendered_temporal_jitter_enabled,
                    captured.rendered_temporal_jitter_x,captured.rendered_temporal_jitter_y,
                    (unsigned long long)(captured.rendered_temporal_resolve_count-previous.rendered_temporal_resolve_count));
                CHECK(!captured.rendered_temporal_jitter_enabled &&
                    captured.rendered_temporal_jitter_x==0.f && captured.rendered_temporal_jitter_y==0.f &&
                    captured.rendered_temporal_resolve_count==previous.rendered_temporal_resolve_count);
                if(pass==0U){a=read_frame(path);CHECK(a!=NULL);}
                else {b=read_frame(path);CHECK(b!=NULL);}
            }
            /* Test the receiver interior, excluding its rasterized silhouette.
             * A camera-jitter pixel at the outer plane edge is not a shadow.
             * The paired opaque control must still darken this same region. */
            size_t dark=0U;
            for(size_t y=48U;y<192U;++y)
                for(size_t x=64U;x<256U;++x)
                {
                    const size_t j=y*WIDTH+x;
                    if((int)a[j*3]-(int)b[j*3]>10||(int)a[j*3+1]-(int)b[j*3+1]>10||
                       (int)a[j*3+2]-(int)b[j*3+2]>10)++dark;
                }
            printf("native %s %s caster darkened pixels=%zu\n",kind==0?"point":kind==1?"spot":"directional",i?"opaque":"mask",dark);
            CHECK(i?dark>100U:dark==0U);
            free(a);free(b);a=NULL;b=NULL;
            OK(henka_scene_set_entity_visible(scene,caster[i],false));
        }
    }
    rc=0;
done:free(a);free(b);henka_scene_destroy(scene);henka_mesh_destroy(receiver_mesh);return rc;
}

int main(int argc,char**argv)
{
    int rc=1;bool owns=false;char directory[128],path[PATH_BYTES];henka_engine* engine=NULL;henka_shader* shader=NULL;
    if(argc!=1&&argc!=2)return 2;
    const char* out=argc==2?argv[1]:directory;
    if(argc==1)
    {
        OK(henka_path_ensure_parent_directory("build/test_tmp/gltf-color-anchor"));
        const int n=snprintf(directory,sizeof directory,"build/test_tmp/gltf-color-%lu",(unsigned long)PROCESS_ID());
        CHECK(n>0&&(size_t)n<sizeof directory&&MAKE_DIR(directory)==0);owns=true;
    }
    for(size_t i=0U;i<sizeof(fixture_names)/sizeof(fixture_names[0]);++i)
    {CHECK(make_path(path,out,fixture_names[i])&&write_fixture(path,fixture_values[i]));}
    henka_engine_config config={0};config.application_name="Native glTF color and material fidelity";
    config.window_width=WIDTH;config.window_height=HEIGHT;config.window_start_hidden=true;
    config.asset_base_path=".";config.user_data_base_path=out;
    OK(henka_engine_create(&config,&engine));
    OK(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED));
    OK(henka_assets_load_shader(henka_engine_get_asset_manager(engine),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader));
    CHECK(check_defaults(engine,shader,out)==0);
    CHECK(check_color(engine,shader,out)==0);
    CHECK(check_shadows(engine,shader,out)==0);
    rc=0;
done:henka_engine_destroy(engine);if(henka_memory_get_allocation_count()!=0U)rc=1;
    if(owns&&rc==0)
    {
        for(size_t i=0U;i<sizeof(fixture_names)/sizeof(fixture_names[0]);++i)
            if(!make_path(path,out,fixture_names[i])||remove(path)!=0)rc=1;
        for(size_t i=0U;i<sizeof(capture_names)/sizeof(capture_names[0]);++i)
            if(!make_path(path,out,capture_names[i])||remove(path)!=0)rc=1;
        if(REMOVE_DIR(out)!=0)rc=1;
    }
    return rc;
}
